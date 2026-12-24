#include <gtest/gtest.h>

#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/CardContent.h"
#include "AltTabPlus.Customization/Catalog.h"

using namespace AltTabPlus::Customization;

namespace
{
    std::vector<std::pair<const char*, Rect>> Parts(const CardContent& content)
    {
        std::vector<std::pair<const char*, Rect>> parts;
        auto add = [&](const char* name, const std::optional<Rect>& rect)
        {
            if (rect)
                parts.emplace_back(name, *rect);
        };
        add("icon", content.icon);
        add("title", content.title);
        add("appName", content.appName);
        add("preview", content.preview);
        add("closeButton", content.closeButton);
        // Hint key and badges sit on top of the preview by design, so they're checked separately.
        return parts;
    }

    void ExpectInsideAndApart(const CardContent& content, double width, double height, const std::string& label)
    {
        const Rect card{0, 0, width, height};
        const auto parts = Parts(content);
        for (const auto& [name, rect] : parts)
        {
            EXPECT_TRUE(card.Contains(rect)) << label << ": " << name << " leaves the card";
        }
        for (const auto& extra : {content.hintKey, content.badges})
        {
            if (extra)
                EXPECT_TRUE(card.Contains(*extra)) << label;
        }
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            for (std::size_t j = i + 1; j < parts.size(); ++j)
            {
                EXPECT_FALSE(parts[i].second.Intersects(parts[j].second))
                    << label << ": " << parts[i].first << " overlaps " << parts[j].first;
            }
        }
    }
}

TEST(CardContent, EveryBuiltInLayoutFitsItsCards)
{
    const Typography typography;
    for (const auto& file : BuiltInLayouts())
    {
        const LayoutDefinition layout = Catalog().LoadLayout(file.name);
        for (const double scale : {1.0, 0.6})
        {
            const double width  = layout.card.width * scale;
            const double height = layout.card.height * scale;
            const auto content  = ComputeCardContent(layout, typography, width, height, scale);
            ExpectInsideAndApart(content, width, height, std::string(file.name) + " @" + std::to_string(scale));
        }
    }
}

TEST(CardContent, OnlyTheLayoutsElementsAppear)
{
    LayoutDefinition layout;
    layout.card.elements = {CardElement::Icon, CardElement::HintKey};
    const auto content   = ComputeCardContent(layout, {}, 96, 96);
    EXPECT_TRUE(content.icon);
    EXPECT_TRUE(content.hintKey);
    EXPECT_FALSE(content.title);
    EXPECT_FALSE(content.preview);
    EXPECT_FALSE(content.closeButton);
    EXPECT_FALSE(content.badges);
}

TEST(CardContent, PreviewCardsHaveAHeaderAboveThePreview)
{
    const LayoutDefinition layout = Catalog().LoadLayout("grid");
    const auto content            = ComputeCardContent(layout, {}, 220, 170);
    ASSERT_TRUE(content.preview && content.title && content.icon && content.closeButton);
    EXPECT_LE(content.title->Bottom(), content.preview->y);
    EXPECT_LT(content.icon->Right(), content.title->x);
    EXPECT_LE(content.title->Right(), content.closeButton->x);
    ASSERT_TRUE(content.badges);
    EXPECT_TRUE(content.preview->Contains(*content.badges));
}

TEST(CardContent, ListRowsRunLeftToRight)
{
    LayoutDefinition layout = Catalog().LoadLayout("search-list");
    layout.card.elements.push_back(CardElement::HintKey);
    layout.card.elements.push_back(CardElement::CloseButton);
    const auto content = ComputeCardContent(layout, {}, 720, 44);
    ASSERT_TRUE(content.hintKey && content.icon && content.title && content.appName && content.badges &&
                content.closeButton);
    EXPECT_LT(content.hintKey->Right(), content.icon->x);
    EXPECT_LT(content.icon->Right(), content.title->x);
    EXPECT_LE(content.title->Right(), content.badges->x);
    EXPECT_LT(content.badges->Right(), content.closeButton->x);
}

TEST(CardContent, ShrunkCardsScaleTheirContent)
{
    const LayoutDefinition layout = Catalog().LoadLayout("compact");
    const auto full               = ComputeCardContent(layout, {}, 88, 88, 1.0);
    const auto half               = ComputeCardContent(layout, {}, 44, 44, 0.5);
    ASSERT_TRUE(full.icon && half.icon);
    EXPECT_NEAR(half.icon->width, full.icon->width / 2, 1.0);
    EXPECT_EQ(half.scale, 0.5);
}

TEST(CardContent, TinyCardsGetNothingRatherThanNegativeSizes)
{
    const auto content = ComputeCardContent(LayoutDefinition{}, {}, 10, 10);
    EXPECT_FALSE(content.icon);
    EXPECT_FALSE(content.title);
}
