#include <gtest/gtest.h>

#include "AltTabPlus.Customization/Color.h"

using namespace AltTabPlus::Customization;

TEST(Color, ParsesAllHexForms)
{
    EXPECT_EQ(ParseHexColor("#F00"), (Color{255, 0, 0, 255}));
    EXPECT_EQ(ParseHexColor("#f008"), (Color{255, 0, 0, 0x88}));
    EXPECT_EQ(ParseHexColor("#1E90FF"), (Color{0x1E, 0x90, 0xFF, 255}));
    EXPECT_EQ(ParseHexColor("#1e90ff80"), (Color{0x1E, 0x90, 0xFF, 0x80}));
}

TEST(Color, RejectsBadHex)
{
    for (const char* bad : {"", "F00", "#", "#12", "#12345", "#GGGGGG", "#1234567", "red"})
    {
        EXPECT_FALSE(ParseHexColor(bad).has_value()) << bad;
    }
}

TEST(Color, FormatsHex)
{
    EXPECT_EQ(ToHex({255, 128, 0, 255}), "#FF8000");
    EXPECT_EQ(ToHex({255, 128, 0, 16}), "#FF800010");
    EXPECT_EQ(ParseHexColor(ToHex({1, 2, 3, 4})), (Color{1, 2, 3, 4}));
}

TEST(Color, ContrastMatchesWcagReferenceValues)
{
    EXPECT_NEAR(ContrastRatio(kBlack, kWhite), 21.0, 0.01);
    EXPECT_NEAR(ContrastRatio(kWhite, kWhite), 1.0, 0.01);
    // #767676 on white is the classic "just passes AA" grey.
    EXPECT_NEAR(ContrastRatio(*ParseHexColor("#767676"), kWhite), 4.54, 0.02);
    EXPECT_NEAR(ContrastRatio(kWhite, *ParseHexColor("#767676")), 4.54, 0.02) << "symmetric";
}

TEST(Color, TranslucentTextIsCompositedFirst)
{
    const Color halfWhite = WithAlpha(kWhite, 128);
    const double ratio    = ContrastRatio(halfWhite, kBlack);
    EXPECT_GT(ratio, 3.0);
    EXPECT_LT(ratio, ContrastRatio(kWhite, kBlack));
    EXPECT_EQ(Composite(halfWhite, kBlack), (Color{128, 128, 128, 255}));
}

TEST(Color, BestTextColor)
{
    EXPECT_EQ(BestTextColor(kWhite), kBlack);
    EXPECT_EQ(BestTextColor(*ParseHexColor("#202020")), kWhite);
    EXPECT_EQ(BestTextColor(*ParseHexColor("#FFD700")), kBlack) << "gold background";
    EXPECT_EQ(BestTextColor(*ParseHexColor("#0050A0")), kWhite) << "dark blue background";
}

TEST(Color, OverKeepsTranslucency)
{
    // Opaque bottom: same as Composite.
    EXPECT_EQ(Over({255, 0, 0, 128}, {0, 0, 255, 255}), Composite({255, 0, 0, 128}, {0, 0, 255, 255}));
    // A faint white card with an orange wash stays faint and turns orange, not opaque peach.
    const Color result = Over({224, 112, 64, 0x30}, {255, 255, 255, 0x0D});
    EXPECT_LT(result.a, 0x48);
    EXPECT_GT(result.a, 0x30);
    EXPECT_GT(result.r, result.b);
    EXPECT_LT(result.g, 200);
    // Nothing over nothing.
    EXPECT_EQ(Over({1, 2, 3, 0}, {4, 5, 6, 0}).a, 0);
}
