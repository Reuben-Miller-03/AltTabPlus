#include <gtest/gtest.h>

#include <algorithm>

#include "AltTabPlus.Customization/DocumentEditor.h"
#include "TestHelpers.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Customization;
using Settings::Json;
using Tests::TempDirectory;

namespace
{
    class DocumentEditorTest : public ::testing::Test
    {
    protected:
        TempDirectory folder;
        Catalog catalog{folder.Path()};
    };

    bool HasContrastProblem(const std::vector<ValidationIssue>& issues)
    {
        return std::any_of(issues.begin(), issues.end(),
                           [](const ValidationIssue& i) { return i.message.find("ontrast") != std::string::npos; });
    }
}

TEST_F(DocumentEditorTest, ShowsTheBaseAndSavesOnlyChangesAsACustomCopy)
{
    DocumentEditor editor(catalog, CatalogKind::Theme, "dark");
    EXPECT_TRUE(editor.IsBuiltIn());
    EXPECT_FALSE(editor.Value("/shape/cardRadius").is_null());
    EXPECT_FALSE(editor.IsOwn("/shape/cardRadius"));

    ASSERT_FALSE(editor.Set("/shape/cardRadius", 3));
    ASSERT_FALSE(editor.Set("/colors/selectedOutline", "#FF8800"));
    EXPECT_EQ(editor.Value("/shape/cardRadius"), 3);
    EXPECT_TRUE(editor.Modified());

    std::string error;
    const auto saved = editor.Save(&error);
    ASSERT_TRUE(saved) << error;
    EXPECT_EQ(*saved, "dark-custom");
    EXPECT_FALSE(editor.Modified());

    const auto file = catalog.FileJson(CatalogKind::Theme, "dark-custom");
    ASSERT_TRUE(file);
    EXPECT_EQ((*file)["basedOn"], "dark");
    EXPECT_EQ((*file)["shape"].size(), 1u) << "only the changed field";
    EXPECT_EQ((*file)["colors"]["selectedOutline"], "#FF8800");
    EXPECT_EQ(catalog.LoadTheme("dark-custom").shape.cardRadius, 3);
}

TEST_F(DocumentEditorTest, EditingAUserThemeRewritesItAndResetRemovesFields)
{
    DocumentEditor first(catalog, CatalogKind::Theme, "light");
    ASSERT_FALSE(first.Set("/shape/cardRadius", 2));
    ASSERT_EQ(first.Save(), "light-custom");

    DocumentEditor editor(catalog, CatalogKind::Theme, "light-custom");
    EXPECT_FALSE(editor.IsBuiltIn());
    EXPECT_TRUE(editor.IsOwn("/shape/cardRadius"));
    editor.Reset("/shape/cardRadius");
    EXPECT_FALSE(editor.IsOwn("/shape/cardRadius"));
    EXPECT_EQ(editor.Value("/shape/cardRadius"),
              DocumentEditor(catalog, CatalogKind::Theme, "light").Value("/shape/cardRadius"));
    ASSERT_EQ(editor.Save(), "light-custom");
    EXPECT_FALSE(catalog.FileJson(CatalogKind::Theme, "light-custom")->contains("shape")) << "empty sections go";
}

TEST_F(DocumentEditorTest, RefusesValuesTheThemeWouldReject)
{
    DocumentEditor editor(catalog, CatalogKind::Theme, "dark");
    EXPECT_TRUE(editor.Set("/shape/cardRadius", 500));
    EXPECT_TRUE(editor.Set("/backdrop/type", "frosted"));
    EXPECT_FALSE(editor.Modified());
}

TEST_F(DocumentEditorTest, ReportsLowContrast)
{
    DocumentEditor editor(catalog, CatalogKind::Theme, "dark");
    EXPECT_FALSE(HasContrastProblem(editor.Check(true)));
    ASSERT_FALSE(editor.Set("/colors/" + std::string(ColorTokens::TextPrimary), "#202020"));
    ASSERT_FALSE(editor.Set("/colors/" + std::string(ColorTokens::CardBackground), "#202020"));
    EXPECT_TRUE(HasContrastProblem(editor.Check(true)));
}

TEST_F(DocumentEditorTest, UnknownNameFallsBackToTheDefault)
{
    DocumentEditor editor(catalog, CatalogKind::Theme, "nope");
    EXPECT_EQ(editor.Name(), "windows-default");
}

TEST_F(DocumentEditorTest, LayoutsWorkTheSameWay)
{
    DocumentEditor editor(catalog, CatalogKind::Layout, "grid");
    EXPECT_TRUE(editor.IsBuiltIn());
    EXPECT_FALSE(editor.Value("/card/width").is_null());
    ASSERT_FALSE(editor.Set("/card/width", 300));
    EXPECT_TRUE(editor.Set("/card/width", 5)) << "below the minimum";
    EXPECT_TRUE(editor.Set("/arrangement", "spiral"));
    ASSERT_EQ(editor.Save(), "grid-custom");
    EXPECT_EQ(catalog.LoadLayout("grid-custom").card.width, 300);
    EXPECT_EQ(catalog.FileJson(CatalogKind::Layout, "grid-custom")->value("basedOn", ""), "grid");
}

TEST_F(DocumentEditorTest, OutlivesTheCatalogItWasMadeFrom)
{
    // The settings window builds editors from a temporary catalog; saving later must still work.
    auto editor = std::make_unique<DocumentEditor>(Catalog(folder.Path()), CatalogKind::Theme, "dark");
    ASSERT_FALSE(editor->Set("/shape/cardRadius", 12));
    std::string error;
    EXPECT_EQ(editor->Save(&error), "dark-custom") << error;
}
