#include <gtest/gtest.h>

#include <fstream>

#include "AltTabPlus.Customization/Library.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Tests::TempDirectory;
using Json = AltTabPlus::Settings::Json;

namespace
{
    class LibraryTest : public ::testing::Test
    {
    protected:
        Json Load(CatalogKind kind, std::string_view name)
        {
            auto json = catalog.FileJson(kind, name);
            return json ? *json : Json();
        }

        TempDirectory folder;
        Catalog catalog{folder.Path()};
    };
}

TEST(LibraryNames, SanitizeMakesSafeLowerCaseNames)
{
    EXPECT_EQ(SanitizeName("My Theme!"), "my-theme");
    EXPECT_EQ(SanitizeName("  --Dark  Blue--  "), "dark-blue");
    EXPECT_EQ(SanitizeName("../../evil"), "evil");
    EXPECT_EQ(SanitizeName("日本"), "custom");
    EXPECT_EQ(SanitizeName(""), "custom");
    EXPECT_EQ(SanitizeName(std::string(100, 'a')).size(), 64u);
}

TEST_F(LibraryTest, UniqueNameAvoidsBuiltInsAndUserFiles)
{
    EXPECT_EQ(UniqueName(catalog, CatalogKind::Theme, "dark"), "dark-2");
    EXPECT_EQ(UniqueName(catalog, CatalogKind::Theme, "Ocean"), "ocean");
    ASSERT_TRUE(SaveUserFile(catalog, CatalogKind::Theme, "ocean", Json::object()));
    EXPECT_EQ(UniqueName(catalog, CatalogKind::Theme, "ocean"), "ocean-2");
}

TEST_F(LibraryTest, SaveLinksTheSchemaAndRefusesBuiltInNames)
{
    ASSERT_TRUE(SaveUserFile(catalog, CatalogKind::Layout, "mine", Json{{"basedOn", "grid"}, {"name", "other"}}));
    const Json saved = Load(CatalogKind::Layout, "mine");
    EXPECT_EQ(saved["$schema"], "../layout.schema.json");
    EXPECT_EQ(saved["name"], "mine") << "the name always matches the file";
    EXPECT_EQ(saved["basedOn"], "grid");
    EXPECT_EQ(saved.begin().key(), "$schema");

    std::string error;
    EXPECT_FALSE(SaveUserFile(catalog, CatalogKind::Layout, "grid", Json::object(), &error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(SaveUserFile(catalog, CatalogKind::Layout, "../escape", Json::object()));
}

TEST_F(LibraryTest, ImportChecksTheFileAndPicksAFreeName)
{
    const Json theme = {{"name", "Sunset"}, {"basedOn", "dark"}, {"colors", {{"cardBackground", "#331100"}}}};
    auto first       = ImportDocument(catalog, CatalogKind::Theme, theme, "ignored");
    ASSERT_TRUE(first.name) << first.error;
    EXPECT_EQ(*first.name, "sunset");
    EXPECT_EQ(Load(CatalogKind::Theme, "sunset")["displayName"], "Sunset");

    auto second = ImportDocument(catalog, CatalogKind::Theme, theme, "ignored");
    ASSERT_TRUE(second.name);
    EXPECT_EQ(*second.name, "sunset-2") << "never overwrites unless asked";

    auto replaced = ImportDocument(catalog, CatalogKind::Theme, theme, "ignored", true);
    ASSERT_TRUE(replaced.name);
    EXPECT_EQ(*replaced.name, "sunset");

    auto builtInName = ImportDocument(catalog, CatalogKind::Theme, Json{{"name", "dark"}}, "x", true);
    ASSERT_TRUE(builtInName.name);
    EXPECT_EQ(*builtInName.name, "dark-2") << "built-ins can't be replaced";
}

TEST_F(LibraryTest, ImportRefusesBrokenFiles)
{
    auto wrongType = ImportDocument(catalog, CatalogKind::Theme, Json::array(), "x");
    EXPECT_FALSE(wrongType.name);

    auto mistakes = ImportDocument(catalog, CatalogKind::Theme, Json{{"shape", {{"cardRadius", 900}}}}, "x");
    EXPECT_FALSE(mistakes.name);
    EXPECT_NE(mistakes.error.find("cardRadius"), std::string::npos) << mistakes.error;

    auto missingBase = ImportDocument(catalog, CatalogKind::Layout, Json{{"basedOn", "not-here"}}, "x");
    EXPECT_FALSE(missingBase.name);
    EXPECT_NE(missingBase.error.find("not-here"), std::string::npos);

    auto badKeys = ImportDocument(
        catalog, CatalogKind::Keymap,
        Json{{"bindings", Json::array({Json{{"keys", "Alt+Nope"}, {"command", "switcher.open"}}})}}, "k");
    EXPECT_FALSE(badKeys.name);
}

TEST_F(LibraryTest, ImportUsesTheFileNameWhenTheDocumentHasNoName)
{
    const auto file = folder.Path() / L"Night Owl.json";
    AltTabPlus::Settings::WriteTextFileAtomic(file, R"({"basedOn": "dark"})");
    auto result = ImportFile(catalog, CatalogKind::Theme, file);
    ASSERT_TRUE(result.name) << result.error;
    EXPECT_EQ(*result.name, "night-owl");

    AltTabPlus::Settings::WriteTextFileAtomic(file, "{ not json");
    EXPECT_FALSE(ImportFile(catalog, CatalogKind::Theme, file).name);
}

TEST_F(LibraryTest, ExportKeepsBuiltInBasesAndFlattensUserChains)
{
    ASSERT_TRUE(SaveUserFile(catalog, CatalogKind::Theme, "base",
                             Json{{"basedOn", "dark"}, {"colors", {{"cardBackground", "#112233"}}}}));
    ASSERT_TRUE(SaveUserFile(catalog, CatalogKind::Theme, "child",
                             Json{{"basedOn", "base"}, {"colors", {{"cardBorder", "#445566"}}}}));

    std::string error;
    const auto base = ExportDocument(catalog, CatalogKind::Theme, "base", &error);
    ASSERT_TRUE(base) << error;
    EXPECT_EQ((*base)["basedOn"], "dark") << "small, and follows the built-in";
    EXPECT_FALSE(base->contains("$schema"));

    const auto child = ExportDocument(catalog, CatalogKind::Theme, "child");
    ASSERT_TRUE(child);
    EXPECT_FALSE(child->contains("basedOn")) << "the recipient won't have \"base\"";
    EXPECT_EQ((*child)["colors"]["cardBackground"], "#112233");
    EXPECT_EQ((*child)["colors"]["cardBorder"], "#445566");
    EXPECT_EQ((*child)["name"], "child");

    const auto builtIn = ExportDocument(catalog, CatalogKind::Keymap, "vim");
    ASSERT_TRUE(builtIn);
    EXPECT_FALSE(builtIn->contains("basedOn"));
    EXPECT_FALSE((*builtIn)["bindings"].empty());

    EXPECT_FALSE(ExportDocument(catalog, CatalogKind::Layout, "nothing"));
}

TEST_F(LibraryTest, ExportedFilesImportElsewhere)
{
    ASSERT_TRUE(SaveUserFile(catalog, CatalogKind::Theme, "base", Json{{"basedOn", "light"}}));
    ASSERT_TRUE(SaveUserFile(catalog, CatalogKind::Theme, "child", Json{{"basedOn", "base"}}));
    const auto file = folder.Path() / L"child-export.json";
    ASSERT_TRUE(ExportFile(catalog, CatalogKind::Theme, "child", file));

    TempDirectory other;
    const Catalog elsewhere(other.Path());
    const auto result = ImportFile(elsewhere, CatalogKind::Theme, file);
    ASSERT_TRUE(result.name) << result.error;
    EXPECT_TRUE(elsewhere.Exists(CatalogKind::Theme, "child"));
}

TEST_F(LibraryTest, AssetsAreCopiedBesideTheFileAndReused)
{
    const auto png = folder.Path() / L"My Sunset.PNG";
    {
        std::ofstream out(png, std::ios::binary);
        const unsigned char header[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13};
        out.write(reinterpret_cast<const char*>(header), sizeof(header));
    }
    std::string error;
    const auto first = ImportAsset(catalog, CatalogKind::Theme, png, &error);
    ASSERT_TRUE(first) << error;
    EXPECT_EQ(*first, "assets/my-sunset.png");
    EXPECT_TRUE(std::filesystem::exists(folder.Path() / L"themes" / L"assets" / L"my-sunset.png"));
    EXPECT_EQ(ImportAsset(catalog, CatalogKind::Theme, png), first); // same file: reused

    {
        std::ofstream out(png, std::ios::binary | std::ios::app);
        out << "different";
    }
    EXPECT_EQ(ImportAsset(catalog, CatalogKind::Theme, png), "assets/my-sunset-2.png");
}

TEST_F(LibraryTest, AssetsMustBePicturesOrVideos)
{
    const auto text = folder.Path() / L"notes.png";
    {
        std::ofstream out(text);
        out << "just some text";
    }
    std::string error;
    EXPECT_FALSE(ImportAsset(catalog, CatalogKind::Theme, text, &error));
    EXPECT_NE(error.find("isn't a picture"), std::string::npos);
    EXPECT_FALSE(ImportAsset(catalog, CatalogKind::Theme, folder.Path() / L"missing.png"));
}
