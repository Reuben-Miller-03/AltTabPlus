// Fuzzing the file loaders: settings, themes, layouts, keymaps, rules
// and profiles are user-written, so malformed or hostile files must never crash or hang the app.
// Every built-in file, plus some hostile seeds, is mutated many times with a fixed seed (so a
// failure reproduces) and fed through the parser, every loader, the theme resolver and the
// layout geometry. Package manifests go through the same loop, and package archives
// get byte-level mutations of a real package, zip bombs and huge entry counts, installed
// into a temporary folder. ATP_FUZZ_ITERATIONS=<n> runs longer.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/KeymapFile.h"
#include "AltTabPlus.Common/Zip.h"
#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Customization/Profiles.h"
#include "AltTabPlus.Customization/Rules.h"
#include "AltTabPlus.Customization/Theme.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"
#include "TestHelpers.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Customization;
using Settings::Json;

namespace
{
    int Iterations()
    {
        char* value      = nullptr;
        std::size_t size = 0;
        int iterations   = 300;
        if (_dupenv_s(&value, &size, "ATP_FUZZ_ITERATIONS") == 0 && value)
        {
            iterations = std::max(1, std::atoi(value));
            free(value);
        }
        return iterations;
    }

    // Byte-level and structural mutations of JSON text.
    class Mutator
    {
    public:
        explicit Mutator(unsigned seed) : m_random(seed) {}

        std::string Mutate(std::string text)
        {
            const int edits = 1 + Pick(4);
            for (int i = 0; i < edits && !text.empty(); ++i)
            {
                const std::size_t at = static_cast<std::size_t>(Pick(static_cast<int>(text.size())));
                switch (Pick(9))
                {
                case 0: text[at] = static_cast<char>(Pick(256)); break;                               // random byte
                case 1: text.erase(at, 1 + static_cast<std::size_t>(Pick(20))); break;                // delete a run
                case 2: text.insert(at, Interesting()); break;                                        // insert a token
                case 3: text.resize(at); break;                                                       // truncate
                case 4: text.insert(at, text.substr(at, static_cast<std::size_t>(Pick(200)))); break; // duplicate
                case 5: text.replace(at, 1, Pick(2) ? "\"" : "\\"); break;                            // break strings
                case 6:
                {
                    // Replace a number or string value with something of another type.
                    const auto colon = text.find(':', at);
                    if (colon != std::string::npos)
                        text.insert(colon + 1, Interesting() + ",");
                    break;
                }
                case 7:  text.insert(at, std::string(static_cast<std::size_t>(1 + Pick(50)), '[')); break;
                default: text.insert(at, "\xEF\xBB\xBF\xC3\x28\xF0\x9F\x98"); break; // BOM, bad UTF-8
                }
            }
            return text;
        }

        int Pick(int n) { return n <= 0 ? 0 : std::uniform_int_distribution<int>(0, n - 1)(m_random); }

    private:
        std::string Interesting()
        {
            static const char* tokens[] = {"null",
                                           "true",
                                           "-1",
                                           "0",
                                           "1e308",
                                           "-1e308",
                                           "1e-320",
                                           "NaN",
                                           "18446744073709551616",
                                           "-9223372036854775809",
                                           "\"\"",
                                           "[]",
                                           "{}",
                                           "\"#ZZZZZZ\"",
                                           "\"{colors}\"",
                                           "\"{cardBackground}@500\"",
                                           "\"system:nope\"",
                                           "\"../../evil\"",
                                           "\"Ctrl+Alt+Del\"",
                                           "\"((((((((((a*)*)*)*)*)*)*)*)*)*\"",
                                           "\"%\"",
                                           "\"999999%\"",
                                           "/* comment */",
                                           "\"\\u0000\"",
                                           "\"\\ud800\""};
            return tokens[Pick(static_cast<int>(std::size(tokens)))];
        }

        std::mt19937 m_random;
    };

    std::vector<std::string> Seeds()
    {
        std::vector<std::string> seeds;
        for (const auto* list : {&BuiltInThemes(), &BuiltInLayouts(), &BuiltInKeymaps()})
            for (const auto& file : *list)
                seeds.emplace_back(file.json);
        seeds.push_back(R"({"appearance": {"theme": "dark", "layout": "grid"}, "input": {"keymap": "vim"},
                            "profiles": {"active": ""}, "windows": {"currentMonitorOnly": true}})");
        seeds.push_back(R"({"rules": [{"name": "x", "match": {"process": "a*.exe", "title": "^T"}, "hide": true,
                            "accent": "#112233", "position": 2, "group": "G"}]})");
        seeds.push_back(R"({"profiles": [{"name": "P", "settings": {"appearance": {"theme": "nord"}},
                            "when": {"monitors": {"min": 2}, "time": {"from": "22:00", "to": "07:00"},
                            "power": "battery", "busy": true, "app": "*.exe"}}]})");
        // Hostile: cycles and self references in colours, extreme sizes, deep nesting.
        seeds.push_back(R"({"colors": {"cardBackground": "{cardBorder}", "cardBorder": "{cardBackground}"},
                            "shape": {"cardRadius": 1e300}})");
        seeds.push_back(R"({"card": {"width": 1e9, "height": 0.0000001, "elements": ["icon","icon","icon"]},
                            "placement": {"maxWidth": "100%", "maxColumns": 100000}})");
        seeds.push_back(std::string(5000, '[') + std::string(5000, ']'));
        seeds.push_back(R"({"formatVersion": 1, "id": "com.example.dusk", "name": "Dusk", "version": "1.2.0-beta.1",
                            "minAppVersion": "1.4.0", "contents": {"themes": ["dusk"], "layouts": ["dusk-cards"],
                            "components": ["badge"], "rules": ["r"]},
                            "pairs": [{"name": "Dusk", "theme": "dusk", "layout": "dusk-cards"}]})");
        return seeds;
    }

    // Everything a loaded file goes through. None of it may throw out, crash or hang.
    void Exercise(const std::string& text, const Settings::SettingsRegistry& registry,
                  const Input::CommandRegistry& commands)
    {
        const auto parsed = Settings::ParseJson(text);
        if (!parsed)
            return;
        const Json& json = *parsed.value;
        std::vector<Settings::ValidationIssue> issues;

        registry.Validate(json);
        Settings::SettingsValues values(registry, json);
        (void)values.ChangedValues();

        const ThemeDocument theme = ParseTheme(json, &issues);
        (void)ThemeToJson(theme);
        for (const bool dark : {false, true})
            (void)ResolveTheme(theme, dark, SystemColors{});

        const LayoutDefinition layout = ParseLayout(json, &issues);
        (void)LayoutToJson(layout);
        GeometryInput input;
        input.workArea = {0, 0, 1920, 1040};
        for (int i = 0; i < 12; ++i)
            input.items.push_back({i % 3 ? 16.0 / 9 : 0.5, 0, std::nullopt});
        input.selected      = 1;
        const auto geometry = ComputeLayout(layout, input);
        (void)geometry.Neighbour(0, NavDirection::Right);
        (void)geometry.PageSize();

        const KeymapDocument keymap = ParseKeymapDocument(json, &issues);
        (void)KeymapDocumentToJson(keymap);
        (void)CheckKeymap(MergeKeymaps(Input::DefaultWindowsKeymap(), keymap), commands);

        (void)RulesToJson(ParseRules(json, &issues));
        (void)ProfilesToJson(ParseProfiles(json, registry, &issues));

        const PackageManifest manifest = ParsePackageManifest(json, &issues);
        (void)PackageManifestToJson(manifest);
        (void)CompareVersions(manifest.version, manifest.minAppVersion);
        (void)IsValidPackageId(manifest.id);
    }

    std::vector<std::uint8_t> Bytes(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    void Save(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes)
    {
        std::ofstream(file, std::ios::binary | std::ios::trunc)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    std::vector<std::uint8_t> Load(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    // Everything under `folder` must be inside packages/ (an install never writes elsewhere).
    bool OnlyPackagesWritten(const std::filesystem::path& folder)
    {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(folder, ec))
        {
            if (entry.path().filename() != L"packages")
                return false;
        }
        return true;
    }
}

TEST(LoaderFuzz, DamagedPackagesNeverCrashHangOrEscape)
{
    AltTabPlus::Tests::TempDirectory work;
    const auto user = work.Path() / L"user";
    std::filesystem::create_directories(user);
    const auto valid = work.Path() / L"valid.alttabpack";
    std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    png.resize(600, 7);
    ASSERT_TRUE(Common::WriteZip(
        valid, {{"package.json", Bytes(R"({"formatVersion": 1, "id": "com.example.fuzz", "name": "Fuzz",
                    "version": "1.0.0", "contents": {"themes": ["t"], "layouts": ["l"], "components": ["c"]},
                    "pairs": [{"theme": "t", "layout": "l"}]})"),
                 true},
                {"themes/t.json", Bytes(R"({"basedOn": "dark", "background": {"kind": "image",
                    "source": "asset:a.png", "fit": "tile"}})"),
                 true},
                {"layouts/l.json", Bytes(R"({"version": 2, "basedOn": "grid", "card": {"template": {"root":
                    {"type": "stack", "children": [{"use": "c"}, {"type": "image", "source": "asset:a.png"}]}}}})"),
                 true},
                {"components/c.json", Bytes(R"({"type": "text", "role": "title"})"), true},
                {"assets/a.png", png, true}}));
    const Catalog catalog(user);
    ASSERT_TRUE(InstallPackage(valid, catalog, "1.4.0").ok) << "the seed itself installs";
    ASSERT_TRUE(UninstallPackage(catalog, "com.example.fuzz"));

    const auto original = Load(valid);
    std::mt19937 random(20261031);
    const auto pick = [&](std::size_t n) { return static_cast<std::size_t>(random() % std::max<std::size_t>(n, 1)); };
    const auto damaged   = work.Path() / L"damaged.alttabpack";
    const int iterations = Iterations();
    int installed        = 0;
    auto slowest         = std::chrono::steady_clock::duration::zero();
    for (int i = 0; i < iterations; ++i)
    {
        auto bytes = original;
        switch (pick(4))
        {
        case 0: // random bytes
            for (std::size_t n = 1 + pick(8); n-- > 0;)
                bytes[pick(bytes.size())] = static_cast<std::uint8_t>(random());
            break;
        case 1: // truncated
            bytes.resize(pick(bytes.size()));
            break;
        case 2: // a 32-bit field (size, offset, count) set to something extreme
        {
            const std::uint32_t values[] = {0,           1,           0xFFFF,
                                            0xFFFFFFFFu, 0x7FFFFFFFu, static_cast<std::uint32_t>(random())};
            const std::uint32_t value    = values[pick(std::size(values))];
            const std::size_t at         = pick(bytes.size() - 4);
            for (int b = 0; b < 4; ++b)
                bytes[at + b] = static_cast<std::uint8_t>(value >> (8 * b));
            break;
        }
        default: // a name changed to something hostile
        {
            static constexpr std::string_view kNames[] = {"../../x", "C:/x", "a\\b", "con", "a:b"};
            const auto name                            = kNames[pick(std::size(kNames))];
            const auto at                              = pick(bytes.size() - name.size());
            std::copy(name.begin(), name.end(), bytes.begin() + static_cast<std::ptrdiff_t>(at));
            break;
        }
        }
        Save(damaged, bytes);
        const auto start  = std::chrono::steady_clock::now();
        const auto result = InstallPackage(damaged, catalog, "1.4.0");
        slowest           = std::max(slowest, std::chrono::steady_clock::now() - start);
        ASSERT_TRUE(OnlyPackagesWritten(user)) << "iteration " << i;
        if (result.ok)
        {
            ++installed;
            (void)catalog.LoadTheme("t");
            (void)catalog.LoadLayout("l");
            UninstallPackage(catalog, result.plan.manifest.id);
        }
    }
    EXPECT_LT(std::chrono::duration_cast<std::chrono::milliseconds>(slowest).count(), 2000);
    RecordProperty("installed", installed);
}

TEST(LoaderFuzz, HugePackagesAreRefusedQuickly)
{
    AltTabPlus::Tests::TempDirectory work;
    const Catalog catalog(work.Path() / L"user");
    const auto file     = work.Path() / L"huge.alttabpack";
    const auto manifest = Bytes(R"({"formatVersion": 1, "id": "com.example.huge", "name": "H", "version": "1.0.0"})");

    std::vector<Common::ZipEntry> many{{"package.json", manifest}};
    for (int i = 0; i < 5000; ++i)
        many.push_back({"assets/" + std::to_string(i) + ".png", {}});
    ASSERT_TRUE(Common::WriteZip(file, many));
    EXPECT_NE(InspectPackage(file, catalog, "1.4.0").FirstError().find("at most 1000"), std::string::npos);

    // A bomb: 60 MB of zeros deflates to about 60 KB.
    ASSERT_TRUE(Common::WriteZip(
        file, {{"package.json", manifest}, {"assets/a.png", std::vector<std::uint8_t>(60 * 1024 * 1024), true}}));
    const auto start = std::chrono::steady_clock::now();
    const auto error = InspectPackage(file, catalog, "1.4.0").FirstError();
    EXPECT_FALSE(error.empty());
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(1)) << "refused without inflating it";
    EXPECT_FALSE(std::filesystem::exists(work.Path() / L"user"));
}

TEST(LoaderFuzz, MalformedFilesNeverCrashOrHang)
{
    Settings::SettingsRegistry registry;
    Settings::RegisterCoreSettings(registry);
    Input::CommandRegistry commands;
    Input::RegisterBuiltInCommands(commands);

    const auto seeds     = Seeds();
    const int iterations = Iterations();
    Mutator mutator(20261029);
    const auto start = std::chrono::steady_clock::now();
    auto slowest     = std::chrono::steady_clock::duration::zero();
    std::string slowInput;
    for (int i = 0; i < iterations; ++i)
    {
        for (const auto& seed : seeds)
        {
            const std::string input = mutator.Mutate(seed);
            const auto before       = std::chrono::steady_clock::now();
            try
            {
                Exercise(input, registry, commands);
            }
            catch (const std::exception& error)
            {
                FAIL() << "threw " << error.what() << " for input:\n" << input.substr(0, 2000);
            }
            const auto took = std::chrono::steady_clock::now() - before;
            if (took > slowest)
            {
                slowest   = took;
                slowInput = input;
            }
        }
    }
    const auto ms = [](auto d) { return std::chrono::duration_cast<std::chrono::milliseconds>(d).count(); };
    EXPECT_LT(ms(slowest), 2000) << "one input took too long (a hang in disguise?):\n" << slowInput.substr(0, 2000);
    RecordProperty("cases", static_cast<int>(iterations * seeds.size()));
    RecordProperty("totalMs", static_cast<int>(ms(std::chrono::steady_clock::now() - start)));
}

// The catalog reads files from disk and follows "basedOn"; hostile names and chains must be
// refused, not followed out of the folder or forever.
TEST(LoaderFuzz, HostileUserFoldersAreHandled)
{
    Tests::TempDirectory folder;
    std::filesystem::create_directories(folder.Path() / L"themes");
    std::filesystem::create_directories(folder.Path() / L"layouts");
    const auto write = [&](const wchar_t* path, const std::string& text)
    { Settings::WriteTextFileAtomic(folder.Path() / path, text); };
    write(L"themes\\a.json", R"({"basedOn": "b"})");
    write(L"themes\\b.json", R"({"basedOn": "a"})");
    write(L"themes\\self.json", R"({"basedOn": "self"})");
    write(L"themes\\escape.json", R"({"basedOn": "../../../../Windows/win"})");
    write(L"themes\\binary.json", std::string("\0\x01\x02\xFF", 4));
    write(L"themes\\empty.json", "");
    write(L"layouts\\deep.json", std::string(100000, '[') + std::string(100000, ']'));
    for (int i = 0; i < 20; ++i) // a chain longer than the depth limit
        write((L"layouts\\chain" + std::to_wstring(i) + L".json").c_str(),
              "{\"basedOn\": \"chain" + std::to_string(i + 1) + "\"}");

    const Catalog catalog(folder.Path());
    for (const char* name : {"a", "b", "self", "escape", "binary", "empty", "../themes/a", ""})
    {
        std::vector<Settings::ValidationIssue> issues;
        const auto theme = catalog.LoadTheme(name, &issues);
        (void)ResolveTheme(theme, true, SystemColors{});
    }
    for (const char* name : {"deep", "chain0"})
    {
        std::vector<Settings::ValidationIssue> issues;
        (void)catalog.LoadLayout(name, &issues);
        EXPECT_FALSE(issues.empty()) << name;
    }
}
