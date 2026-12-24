#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "AltTabPlus.Common/Hash.h"
#include "AltTabPlus.Customization/Gallery.h"
#include "AltTabPlus.Settings/Json.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::Json;

namespace
{
    const std::string kHash(64, 'a');

    Json Entry(std::string id = "com.example.dusk", std::string version = "1.0.0")
    {
        return Json{{"id", std::move(id)},
                    {"name", "Dusk"},
                    {"version", std::move(version)},
                    {"author", "Someone"},
                    {"description", "Warm colours for evenings"},
                    {"tags", {"dark", "list"}},
                    {"file", "packages/dusk.alttabpack"},
                    {"preview", "previews/dusk.png"},
                    {"size", 1234},
                    {"sha256", kHash}};
    }

    Json Index(Json packages)
    {
        return Json{{"formatVersion", 1}, {"name", "Test"}, {"packages", std::move(packages)}};
    }

    GalleryEntry Parsed(const Json& entry, std::vector<ValidationIssue>* issues = nullptr)
    {
        const auto index = ParseGalleryIndex(Index(Json::array({entry})).dump(), issues);
        return index.packages.empty() ? GalleryEntry{} : index.packages[0];
    }

    PackageManifest Installed(std::string id, std::string version)
    {
        PackageManifest m;
        m.id      = std::move(id);
        m.version = std::move(version);
        return m;
    }
}

TEST(Hash, Sha256MatchesKnownValues)
{
    using AltTabPlus::Common::Sha256Hex;
    EXPECT_EQ(Sha256Hex({}), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const std::string abc = "abc";
    EXPECT_EQ(Sha256Hex(std::span(reinterpret_cast<const std::uint8_t*>(abc.data()), abc.size())),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(Gallery, LocationsAreHttpsOrAbsolutePaths)
{
    const auto web = ParseGalleryLocation("https://raw.githubusercontent.com/o/r/master/gallery/index.json");
    ASSERT_TRUE(web);
    EXPECT_FALSE(web->local);
    EXPECT_EQ(web->host, "raw.githubusercontent.com");
    EXPECT_EQ(web->path, "/o/r/master/gallery/index.json");
    EXPECT_EQ(GalleryLocationText(*web), "https://raw.githubusercontent.com/o/r/master/gallery/index.json");

    const auto local = ParseGalleryLocation("C:\\gallery\\index.json");
    ASSERT_TRUE(local);
    EXPECT_TRUE(local->local);

    for (const char* bad : {"", "http://example.com/index.json", "ftp://example.com/x", "https://example.com",
                            "https://user@example.com/x", "https://example.com:8080/x", "https://example.com/x?y=1",
                            "https://example.com/x#y", "https://localhost/x", "https://example.com/a/../b",
                            "gallery\\index.json", "file:///C:/index.json"})
        EXPECT_FALSE(ParseGalleryLocation(bad)) << bad;
    EXPECT_TRUE(ParseGalleryLocation(kDefaultGallerySource));
}

TEST(Gallery, ItemsStayInTheIndexFolder)
{
    const auto web  = *ParseGalleryLocation("https://example.com/g/index.json");
    const auto item = ResolveGalleryItem(web, "packages/dusk.alttabpack");
    ASSERT_TRUE(item);
    EXPECT_EQ(GalleryLocationText(*item), "https://example.com/g/packages/dusk.alttabpack");

    const auto local     = *ParseGalleryLocation("C:\\g\\index.json");
    const auto localItem = ResolveGalleryItem(local, "previews/dusk.png");
    ASSERT_TRUE(localItem);
    EXPECT_EQ(localItem->file, std::filesystem::path(L"C:\\g\\previews\\dusk.png"));

    for (const char* bad : {"", "../x.alttabpack", "a/../../x", "/x", "a//b", ".hidden/x", "a\\b", "https://e.com/x",
                            "a/b?c", "C:x", "a b"})
    {
        EXPECT_FALSE(IsSafeGalleryPath(bad)) << bad;
        EXPECT_FALSE(ResolveGalleryItem(web, bad)) << bad;
    }
}

TEST(Gallery, IndexRoundTripsAndKeepsGoodEntries)
{
    std::vector<ValidationIssue> issues;
    const auto entry = Parsed(Entry(), &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(entry.id, "com.example.dusk");
    EXPECT_EQ(entry.tags, (std::vector<std::string>{"dark", "list"}));
    EXPECT_EQ(entry.size, 1234u);

    GalleryIndex index;
    index.name       = "Test";
    index.packages   = {entry};
    const auto again = ParseGalleryIndex(GalleryIndexToJson(index).dump(), nullptr);
    ASSERT_EQ(again.packages.size(), 1u);
    EXPECT_EQ(again.packages[0], entry);
    EXPECT_EQ(again.name, "Test");
}

TEST(Gallery, BadEntriesAreLeftOutWithAReason)
{
    const auto with = [](const char* key, Json value)
    {
        auto e = Entry();
        e[key] = std::move(value);
        return e;
    };
    const std::vector<Json> bad = {
        with("id", "Not An Id"),
        with("name", ""),
        with("version", "1.0"),
        with("minAppVersion", "soon"),
        with("file", "../outside.alttabpack"),
        with("file", "packages/dusk.zip"),
        with("file", "https://evil.example/x.alttabpack"),
        with("preview", "previews/dusk.svg"),
        with("preview", "../dusk.png"),
        with("size", 0),
        with("size", -5),
        with("size", kMaxGalleryPackageBytes + 1),
        with("sha256", "abc"),
        with("sha256", std::string(64, 'z')),
        Json("not an object"),
    };
    for (const auto& entry : bad)
    {
        std::vector<ValidationIssue> issues;
        EXPECT_EQ(
            ParseGalleryIndex(Index(Json::array({entry, Entry("com.example.ok")})).dump(), &issues).packages.size(), 1u)
            << entry.dump();
        EXPECT_EQ(issues.size(), 1u) << entry.dump();
    }

    std::vector<ValidationIssue> issues;
    const auto twice =
        ParseGalleryIndex(Index(Json::array({Entry(), Entry("com.example.dusk", "2.0.0")})).dump(), &issues);
    ASSERT_EQ(twice.packages.size(), 1u);
    EXPECT_EQ(twice.packages[0].version, "1.0.0") << "the first entry for an id wins";
    EXPECT_EQ(issues.size(), 1u);

    auto upper      = Entry();
    upper["sha256"] = std::string(64, 'A');
    EXPECT_EQ(Parsed(upper).sha256, kHash) << "hex digits in either case";
}

TEST(Gallery, WholeIndexProblems)
{
    for (const char* text :
         {"", "[]", "{", R"({"packages": []})", R"({"formatVersion": 2, "packages": []})", R"({"formatVersion": 1})"})
    {
        std::vector<ValidationIssue> issues;
        EXPECT_TRUE(ParseGalleryIndex(text, &issues).packages.empty()) << text;
        ASSERT_FALSE(issues.empty()) << text;
        EXPECT_EQ(issues[0].severity, ValidationIssue::Severity::Error) << text;
    }

    Json many = Json::array();
    for (std::size_t i = 0; i < kMaxGalleryEntries + 5; ++i)
        many.push_back(Entry("com.example.p" + std::to_string(i)));
    std::vector<ValidationIssue> issues;
    EXPECT_EQ(ParseGalleryIndex(Index(many).dump(), &issues).packages.size(), kMaxGalleryEntries);
    EXPECT_EQ(issues.size(), 1u);
}

TEST(Gallery, StatusComparesWithWhatIsInstalled)
{
    auto entry          = Parsed(Entry("com.example.dusk", "1.2.0"));
    entry.minAppVersion = "1.0.0";
    EXPECT_EQ(StatusOf(entry, {}, "1.4.0").state, GalleryState::Available);
    EXPECT_EQ(StatusOf(entry, {Installed("com.example.dusk", "1.2.0")}, "1.4.0").state, GalleryState::Installed);
    const auto update = StatusOf(entry, {Installed("com.example.dusk", "1.1.0")}, "1.4.0");
    EXPECT_EQ(update.state, GalleryState::UpdateAvailable);
    EXPECT_EQ(update.installedVersion, "1.1.0");
    EXPECT_EQ(StatusOf(entry, {Installed("com.example.dusk", "2.0.0")}, "1.4.0").state, GalleryState::NewerInstalled);
    EXPECT_EQ(StatusOf(entry, {Installed("com.example.other", "1.2.0")}, "1.4.0").state, GalleryState::Available);

    entry.minAppVersion = "2.0.0";
    EXPECT_EQ(StatusOf(entry, {}, "1.4.0").state, GalleryState::NeedsNewerApp);
    EXPECT_EQ(StatusOf(entry, {Installed("com.example.dusk", "1.1.0")}, "1.4.0").state, GalleryState::NeedsNewerApp);
    EXPECT_EQ(StatusOf(entry, {Installed("com.example.dusk", "1.2.0")}, "1.4.0").state, GalleryState::Installed)
        << "what's installed stays installed";
}

TEST(Gallery, SearchMatchesEveryWord)
{
    const auto entry = Parsed(Entry());
    EXPECT_TRUE(GalleryMatches(entry, ""));
    EXPECT_TRUE(GalleryMatches(entry, "dusk"));
    EXPECT_TRUE(GalleryMatches(entry, "WARM dark"));
    EXPECT_TRUE(GalleryMatches(entry, "someone"));
    EXPECT_TRUE(GalleryMatches(entry, "  list  "));
    EXPECT_FALSE(GalleryMatches(entry, "dusk light"));
}

TEST(Gallery, DownloadsMustMatchTheIndex)
{
    const auto entry = Parsed(Entry());
    EXPECT_EQ(CheckGalleryDownload(entry, 1234, kHash), "");
    EXPECT_EQ(CheckGalleryDownload(entry, 1234, std::string(64, 'A')), "");
    EXPECT_NE(CheckGalleryDownload(entry, 1235, kHash), "");
    EXPECT_NE(CheckGalleryDownload(entry, 1234, std::string(64, 'b')), "");

    PackagePlan plan;
    plan.manifest.id      = "com.example.dusk";
    plan.manifest.version = "1.0.0";
    EXPECT_EQ(CheckGalleryPackage(entry, plan), "");
    plan.manifest.version = "1.0.1";
    EXPECT_NE(CheckGalleryPackage(entry, plan), "");
    plan.manifest.version = "1.0.0";
    plan.manifest.id      = "com.example.other";
    EXPECT_NE(CheckGalleryPackage(entry, plan), "");
}
