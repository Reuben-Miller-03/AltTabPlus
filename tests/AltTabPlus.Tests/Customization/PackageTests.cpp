#include <gtest/gtest.h>

#include <chrono>
#include <fstream>
#include <string>
#include <vector>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Zip.h"
#include "AltTabPlus.Customization/Background.h"
#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/DocumentEditor.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Settings/Json.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Common::ZipEntry;
using AltTabPlus::Settings::Json;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    constexpr std::string_view kApp = "1.4.0";

    std::vector<std::uint8_t> Bytes(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    // Enough of a PNG for content sniffing, plus noise so files differ.
    std::vector<std::uint8_t> Png(std::size_t size, std::uint32_t seed)
    {
        std::vector<std::uint8_t> bytes{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        bytes.resize(std::max<std::size_t>(size, 16));
        for (std::size_t i = 8; i < bytes.size(); ++i)
        {
            seed     = seed * 1664525u + 1013904223u;
            bytes[i] = static_cast<std::uint8_t>(seed >> 24);
        }
        return bytes;
    }

    void Write(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes)
    {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    void Write(const std::filesystem::path& file, std::string_view text)
    {
        Write(file, Bytes(text));
    }

    std::vector<std::uint8_t> Load(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    PackageManifest Manifest(std::string version = "1.0.0")
    {
        PackageManifest m;
        m.id      = "com.example.dusk";
        m.name    = "Dusk";
        m.version = std::move(version);
        m.author  = "Someone";
        return m;
    }

    // Writes a package by hand, for packages ExportPackage would never make.
    std::filesystem::path HandMade(const TempDirectory& folder, const Json& manifest, std::vector<ZipEntry> files)
    {
        const auto file = folder.Path() / L"hand.alttabpack";
        files.insert(files.begin(), ZipEntry{"package.json", Bytes(manifest.dump())});
        EXPECT_TRUE(AltTabPlus::Common::WriteZip(file, files));
        return file;
    }

    Json HandManifest(Json contents)
    {
        return Json{{"formatVersion", 1},
                    {"id", "com.example.hand"},
                    {"name", "Hand"},
                    {"version", "1.0.0"},
                    {"contents", std::move(contents)}};
    }

    // A document with each file reference replaced by its file's size and hash, so documents
    // from different folders compare equal when they'd draw the same.
    Json WithFileContents(Json json)
    {
        for (const auto& pointer : FileReferences(json))
        {
            auto& value      = json.at(Json::json_pointer(pointer));
            const auto bytes = Load(std::filesystem::path(AltTabPlus::Common::ToUtf16(value.get<std::string>())));
            value            = std::to_string(bytes.size()) + ":" +
                               std::to_string(std::hash<std::string>{}(std::string(bytes.begin(), bytes.end())));
        }
        return json;
    }

    Json Comparable(const Catalog& catalog, CatalogKind kind, std::string_view name)
    {
        auto json = catalog.ResolvedJson(kind, name);
        EXPECT_TRUE(json) << name;
        return json ? WithFileContents(std::move(*json)) : Json();
    }

    std::string Errors(const PackagePlan& plan)
    {
        std::string out;
        for (const auto& issue : plan.issues)
            out += issue.message + "\n";
        return out;
    }

    // A user folder with a themed look: a theme with a background picture, a layout whose card
    // template uses a component that shows another picture, and a keymap.
    void MakeLook(const std::filesystem::path& user)
    {
        Write(user / L"themes" / L"pics" / L"sky.png", Png(4000, 1));
        Write(user / L"themes" / L"dusk.json", R"({"version": 1, "displayName": "Dusk", "basedOn": "dark",
            "background": {"kind": "image", "source": "pics/sky.png", "fit": "fill"}})");
        Write(user / L"themes" / L"dusk-strong.json", R"({"version": 1, "basedOn": "dusk",
            "background": {"tintOpacity": 0.5}})");
        Write(user / L"components" / L"logo.png", Png(500, 2));
        Write(user / L"components" / L"badge.json", R"({"type": "image", "source": "logo.png", "size": 16})");
        Write(user / L"layouts" / L"dusk-cards.json", R"({"version": 2, "basedOn": "grid",
            "card": {"template": {"root": {"type": "stack", "children": [
                {"type": "icon", "size": 20}, {"use": "badge"}, {"type": "text", "role": "title"}]}}}})");
        Write(user / L"keymaps" / L"dusk-keys.json", R"({"version": 1, "basedOn": "windows",
            "bindings": [{"keys": "J", "command": "nav.down"}]})");
    }
}

TEST(Package, IdsAndVersions)
{
    EXPECT_TRUE(IsValidPackageId("com.example.dusk"));
    EXPECT_TRUE(IsValidPackageId("io.my-themes.a1"));
    for (const char* bad : {"", "dusk", "Com.Example", "com..x", ".com.x", "com.x.", "com/x", "com\\x.y", "a.b c"})
        EXPECT_FALSE(IsValidPackageId(bad)) << bad;

    EXPECT_EQ(CompareVersions("1.2.0", "1.10.0"), -1);
    EXPECT_EQ(CompareVersions("v2.0.0", "1.99.99"), 1);
    EXPECT_EQ(CompareVersions("1.0.0-beta", "1.0.0"), -1);
    EXPECT_EQ(CompareVersions("1.0.0+build.5", "1.0.0"), 0);
    EXPECT_FALSE(CompareVersions("1.0", "1.0.0"));
    EXPECT_FALSE(CompareVersions("1.0.x", "1.0.0"));
}

TEST(Package, ManifestRoundTrips)
{
    auto m          = Manifest();
    m.description   = "Warm colours";
    m.minAppVersion = "1.4.0";
    m.themes        = {"dusk"};
    m.layouts       = {"dusk-cards"};
    m.components    = {"badge"};
    m.pairs         = {{"Dusk", "dusk", "dusk-cards"}};
    std::vector<ValidationIssue> issues;
    EXPECT_EQ(ParsePackageManifest(PackageManifestToJson(m), &issues), m);
    EXPECT_TRUE(issues.empty());

    const auto parsed =
        ParsePackageManifest(Json::parse(R"({"formatVersion": 1, "id": "a.b", "name": "x", "version": "1.0.0",
            "contents": {"themes": ["t", 3], "rules": ["r"]}, "pairs": [{"theme": "t"}], "extra": 1})"),
                             &issues);
    EXPECT_EQ(parsed.themes, std::vector<std::string>{"t"});
    EXPECT_TRUE(parsed.pairs.empty());
    EXPECT_EQ(issues.size(), 4u) << "bad name, rules not yet, pair without layout, unknown key";
}

TEST(Package, ExportThenInstallOnACleanFolderGivesTheSameLook)
{
    TempDirectory from, to, out;
    MakeLook(from.Path());
    const Catalog source(from.Path());

    auto m          = Manifest();
    m.themes        = {"dusk", "dusk-strong"};
    m.layouts       = {"dusk-cards"};
    m.keymaps       = {"dusk-keys"};
    m.pairs         = {{"Dusk", "dusk", "dusk-cards"}, {"Broken", "dusk", "nowhere"}};
    const auto file = out.Path() / L"dusk.alttabpack";
    std::string error;
    std::vector<ValidationIssue> warnings;
    ASSERT_TRUE(ExportPackage(source, m, file, &error, &warnings)) << error;

    const Catalog target(to.Path());
    const auto plan = InspectPackage(file, target, kApp);
    ASSERT_TRUE(plan.CanInstall()) << Errors(plan);
    EXPECT_EQ(plan.manifest.components, std::vector<std::string>{"badge"}) << "found through the layout";
    EXPECT_EQ(plan.manifest.pairs.size(), 1u) << "the pair with a missing layout is dropped";
    EXPECT_EQ(plan.assetCount, 2u);
    EXPECT_EQ(plan.items.size(), 5u);

    const auto result = InstallPackage(file, target, kApp);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_TRUE(std::filesystem::exists(to.Path() / L"packages" / L"com.example.dusk" / L"assets" / L"sky.png"));

    for (const auto* name : {"dusk", "dusk-strong"})
        EXPECT_EQ(Comparable(target, CatalogKind::Theme, name), Comparable(source, CatalogKind::Theme, name)) << name;
    EXPECT_EQ(Comparable(target, CatalogKind::Layout, "dusk-cards"),
              Comparable(source, CatalogKind::Layout, "dusk-cards"));
    EXPECT_EQ(WithFileContents(target.Components().at("badge")), WithFileContents(source.Components().at("badge")));
    EXPECT_EQ(source.Components().at("badge")["source"].get<std::string>().find("logo.png") != std::string::npos, true);
    std::vector<ValidationIssue> issues;
    target.LoadTheme("dusk", &issues);
    target.LoadLayout("dusk-cards", &issues);
    EXPECT_TRUE(issues.empty()) << issues.front().message;
    EXPECT_EQ(target.LoadKeymap("dusk-keys").bindings.size(), source.LoadKeymap("dusk-keys").bindings.size());

    const auto names = target.Names(CatalogKind::Theme);
    EXPECT_EQ(names.back(), "dusk-strong") << "package files come after built-ins";
    EXPECT_TRUE(target.IsReadOnly(CatalogKind::Theme, "dusk"));
    EXPECT_FALSE(target.IsUserFile(CatalogKind::Theme, "dusk"));

    // Installed files can't be changed in place: editing one saves the user's own copy.
    DocumentEditor editor(target, CatalogKind::Theme, "dusk");
    EXPECT_TRUE(editor.IsBuiltIn());
    editor.Set("/background/tintOpacity", 0.3);
    const auto saved = editor.Save();
    ASSERT_TRUE(saved);
    EXPECT_EQ(*saved, "dusk-custom");
    EXPECT_EQ(Comparable(target, CatalogKind::Theme, "dusk-custom")["background"]["source"],
              Comparable(source, CatalogKind::Theme, "dusk")["background"]["source"])
        << "the copy still finds the package's picture";
}

TEST(Package, UpdatesReplaceAndUninstallRemoves)
{
    TempDirectory from, to, out;
    MakeLook(from.Path());
    const Catalog source(from.Path());
    const Catalog target(to.Path());
    auto m         = Manifest("1.1.0");
    m.themes       = {"dusk", "dusk-strong"};
    const auto v11 = out.Path() / L"v11.alttabpack";
    ASSERT_TRUE(ExportPackage(source, m, v11));
    m.version      = "1.0.0";
    m.themes       = {"dusk"};
    const auto v10 = out.Path() / L"v10.alttabpack";
    ASSERT_TRUE(ExportPackage(source, m, v10));
    m.version      = "2.0.0";
    const auto v20 = out.Path() / L"v20.alttabpack";
    ASSERT_TRUE(ExportPackage(source, m, v20));

    ASSERT_TRUE(InstallPackage(v11, target, kApp).ok);
    EXPECT_TRUE(target.Exists(CatalogKind::Theme, "dusk-strong"));
    const auto older = InstallPackage(v10, target, kApp);
    EXPECT_FALSE(older.ok);
    EXPECT_NE(older.error.find("newer version (1.1.0)"), std::string::npos);
    EXPECT_EQ(older.plan.installedVersion, "1.1.0");
    EXPECT_TRUE(InstallPackage(v11, target, kApp).ok) << "reinstalling the same version repairs it";

    ASSERT_TRUE(InstallPackage(v20, target, kApp).ok);
    EXPECT_FALSE(target.Exists(CatalogKind::Theme, "dusk-strong")) << "the new version's files replace the old";
    const auto installed = InstalledPackages(target);
    ASSERT_EQ(installed.size(), 1u);
    EXPECT_EQ(installed[0].manifest.version, "2.0.0");
    EXPECT_FALSE(std::filesystem::exists(to.Path() / L"packages" / L".old-com.example.dusk"));

    ASSERT_TRUE(UninstallPackage(target, "com.example.dusk"));
    EXPECT_FALSE(target.Exists(CatalogKind::Theme, "dusk"));
    EXPECT_TRUE(InstalledPackages(target).empty());
    std::vector<ValidationIssue> issues;
    EXPECT_EQ(target.LoadTheme("dusk", &issues).name, kDefaultTheme) << "falls back with a warning";
    EXPECT_FALSE(issues.empty());
    EXPECT_FALSE(UninstallPackage(target, "..\\x.y"));
}

TEST(Package, UserFilesWinOverPackageFiles)
{
    TempDirectory from, to, out;
    MakeLook(from.Path());
    Write(to.Path() / L"themes" / L"dusk.json", R"({"version": 1, "displayName": "Mine"})");
    auto m          = Manifest();
    m.themes        = {"dusk"};
    const auto file = out.Path() / L"p.alttabpack";
    ASSERT_TRUE(ExportPackage(Catalog(from.Path()), m, file));
    const Catalog target(to.Path());
    const auto result = InstallPackage(file, target, kApp);
    ASSERT_TRUE(result.ok);
    ASSERT_EQ(result.plan.items.size(), 1u);
    EXPECT_NE(result.plan.items[0].note.find("yours is used"), std::string::npos);
    EXPECT_EQ(target.FileJson(CatalogKind::Theme, "dusk")->value("displayName", ""), "Mine");
    EXPECT_FALSE(target.IsReadOnly(CatalogKind::Theme, "dusk"));
}

TEST(Package, HostilePackagesAreRefusedBeforeAnythingIsWritten)
{
    TempDirectory folder, user;
    const Catalog catalog(user.Path());
    const auto refused = [&](const Json& manifest, std::vector<ZipEntry> files, std::string_view expected)
    {
        const auto file   = HandMade(folder, manifest, std::move(files));
        const auto result = InstallPackage(file, catalog, kApp);
        EXPECT_FALSE(result.ok) << expected;
        EXPECT_NE(Errors(result.plan).find(expected), std::string::npos) << Errors(result.plan);
        EXPECT_FALSE(std::filesystem::exists(user.Path() / L"packages" / L"com.example.hand"));
    };
    const Json theme = HandManifest({{"themes", {"t"}}});
    const auto png   = Png(100, 3);

    refused(theme, {{"themes/t.json", Bytes(R"({"background": {"kind": "image", "source": "C:/Windows/x.png"}})")}},
            "outside the package");
    refused(theme, {{"themes/t.json", Bytes(R"({"background": {"kind": "image", "source": "../../x.png"}})")}},
            "outside the package");
    refused(theme, {{"themes/t.json", Bytes(R"({"background": {"kind": "image", "source": "asset:../x.png"}})")}},
            "isn't in the package");
    refused(theme, {{"themes/t.json", Bytes(R"({"background": {"kind": "image", "source": "asset:gone.png"}})")}},
            "isn't in the package");
    refused(theme, {{"themes/t.json", Bytes("{}")}, {"assets/run.png", Bytes("MZ\x90 an executable")}},
            "isn't a picture or a video");
    refused(theme, {}, "isn't in it");
    refused(theme, {{"themes/t.json", Bytes("{ not json")}}, "themes/t.json");
    refused(theme, {{"themes/t.json", Bytes(R"({"basedOn": "somewhere-else"})")}}, "isn't built in or in the package");
    refused(HandManifest({{"themes", {"dark"}}}), {{"themes/dark.json", Bytes("{}")}}, "built-in");
    refused(HandManifest({{"themes", {"../evil"}}}), {}, "isn't a valid theme name");
    refused(Json{{"formatVersion", 1}, {"id", "../../evil"}, {"name", "x"}, {"version", "1.0.0"}}, {},
            "isn't a valid package id");
    refused(Json{{"formatVersion", 9}, {"id", "com.example.hand"}, {"name", "x"}, {"version", "1.0.0"}}, {},
            "newer version of AltTab+");
    auto needsNewer             = HandManifest(Json::object());
    needsNewer["minAppVersion"] = "9.0.0";
    refused(needsNewer, {}, "needs AltTab+ 9.0.0 or newer");
    refused(theme, {{"../escape.json", Bytes("{}")}}, "unsafe file name");

    // Not a package at all, and a zip bomb.
    const auto plain = folder.Path() / L"plain.alttabpack";
    ASSERT_TRUE(AltTabPlus::Common::WriteZip(plain, {{"readme.txt", Bytes("hi")}}));
    EXPECT_NE(InspectPackage(plain, catalog, kApp).FirstError().find("no package.json"), std::string::npos);
    ASSERT_TRUE(AltTabPlus::Common::WriteZip(
        plain, {{"package.json", Bytes(theme.dump())}, {"assets/a.png", std::vector<std::uint8_t>(40'000'000), true}}));
    EXPECT_NE(InspectPackage(plain, catalog, kApp).FirstError().find("zip bomb"), std::string::npos);

    // Unlisted files and not-yet-supported contents are warnings, and aren't installed.
    auto extras       = HandManifest({{"themes", {"t"}}, {"rules", {"r"}}});
    const auto file   = HandMade(folder, extras,
                                 {{"themes/t.json", Bytes("{}")},
                                  {"themes/hidden.json", Bytes("{}")},
                                  {"assets/a.png", png},
                                  {"notes.txt", Bytes("x")}});
    const auto result = InstallPackage(file, catalog, kApp);
    ASSERT_TRUE(result.ok) << result.error;
    const auto warnings = Errors(result.plan);
    EXPECT_NE(warnings.find("packages can't install rules yet"), std::string::npos) << warnings;
    EXPECT_NE(warnings.find("themes/hidden.json isn't listed"), std::string::npos) << warnings;
    EXPECT_NE(warnings.find("notes.txt isn't listed"), std::string::npos) << warnings;
    EXPECT_FALSE(catalog.Exists(CatalogKind::Theme, "hidden"));
    EXPECT_FALSE(std::filesystem::exists(user.Path() / L"packages" / L"com.example.hand" / L"notes.txt"));
}

TEST(Package, FiftyMegabytesInstallInUnderTwoSeconds)
{
    TempDirectory from, to, out;
    MakeLook(from.Path());
    Write(from.Path() / L"themes" / L"big.png", Png(49 * 1024 * 1024, 7));
    Write(from.Path() / L"themes" / L"big.json",
          R"({"version": 1, "background": {"kind": "image", "source": "big.png"}})");
    auto m          = Manifest();
    m.themes        = {"big"};
    const auto file = out.Path() / L"big.alttabpack";
    ASSERT_TRUE(ExportPackage(Catalog(from.Path()), m, file));

    const auto start  = std::chrono::steady_clock::now();
    const auto result = InstallPackage(file, Catalog(to.Path()), kApp);
    const auto took   = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    ASSERT_TRUE(result.ok) << result.error;
#ifdef NDEBUG
    EXPECT_LT(took, 2.0);
#else
    EXPECT_LT(took, 10.0) << "Debug builds are slower; the 2 s budget is checked in Release";
#endif
    std::printf("[ info ] 50 MB package installed in %.2f s\n", took);
}
