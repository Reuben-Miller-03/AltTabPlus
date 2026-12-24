#include <gtest/gtest.h>

#include <algorithm>

#include "AltTabPlus.Customization/Theme.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::MergeJson;
using AltTabPlus::Settings::ParseJson;
using Severity = ValidationIssue::Severity;

namespace
{
    Json Parse(const char* text)
    {
        auto result = ParseJson(text);
        EXPECT_TRUE(result) << result.error;
        return result.value.value_or(Json::object());
    }

    SystemColors System()
    {
        SystemColors system;
        system.accent      = {0, 120, 215, 255};
        system.accentLight = {{{50, 150, 230, 255}, {100, 180, 240, 255}, {150, 210, 250, 255}}};
        system.accentDark  = {{{0, 90, 160, 255}, {0, 60, 110, 255}, {0, 30, 60, 255}}};
        return system;
    }

    ResolvedTheme Resolve(const char* json, bool dark = true, std::vector<ValidationIssue>* parseIssues = nullptr)
    {
        return ResolveTheme(ParseTheme(Parse(json), parseIssues), dark, System());
    }

    bool HasIssue(const std::vector<ValidationIssue>& issues, const std::string& path, Severity severity)
    {
        return std::any_of(issues.begin(), issues.end(),
                           [&](const auto& i) { return i.path == path && i.severity == severity; });
    }

    int Errors(const std::vector<ValidationIssue>& issues)
    {
        return static_cast<int>(
            std::count_if(issues.begin(), issues.end(), [](const auto& i) { return i.severity == Severity::Error; }));
    }
}

TEST(Theme, EmptyThemeResolvesEveryTokenFromTheDefaults)
{
    for (bool dark : {true, false})
    {
        const auto theme = Resolve("{}", dark);
        EXPECT_EQ(theme.colors.size(), AllColorTokens().size());
        EXPECT_EQ(Errors(theme.issues), 0) << (dark ? "dark" : "light");
        for (const auto& issue : theme.issues)
        {
            ADD_FAILURE() << "default palette should pass contrast: " << issue.message;
        }
    }
    EXPECT_EQ(Resolve("{}", true).Get(ColorTokens::TextPrimary), kWhite);
    EXPECT_EQ(Resolve("{}", false).Get(ColorTokens::TextPrimary), *ParseHexColor("#1A1A1A"));
}

TEST(Theme, LiteralsSystemColoursReferencesAndOpacity)
{
    const auto theme = Resolve(R"({"colors": {
        "cardBackground": "#102030",
        "selectedOutline": "system:accent",
        "matchHighlight": "system:accentDark2",
        "cardSelected": "{selectedOutline}",
        "cardHover": "{cardBackground}@50",
        "shadow": "transparent"
    }})");
    EXPECT_EQ(theme.Get(ColorTokens::CardBackground), (Color{0x10, 0x20, 0x30, 255}));
    EXPECT_EQ(theme.Get(ColorTokens::SelectedOutline), (Color{0, 120, 215, 255}));
    EXPECT_EQ(theme.Get(ColorTokens::MatchHighlight), (Color{0, 60, 110, 255}));
    EXPECT_EQ(theme.Get(ColorTokens::CardSelected), theme.Get(ColorTokens::SelectedOutline));
    EXPECT_EQ(theme.Get(ColorTokens::CardHover), (Color{0x10, 0x20, 0x30, 128}));
    EXPECT_EQ(theme.Get(ColorTokens::Shadow).a, 0);
}

TEST(Theme, AutoPicksReadableTextForItsBackground)
{
    const auto light = Resolve(R"({"colors": {"badgeBackground": "#FFE000", "badgeText": "auto"}})");
    EXPECT_EQ(light.Get(ColorTokens::BadgeText), kBlack);
    const auto dark = Resolve(R"({"colors": {"badgeBackground": "#202080", "badgeText": "auto"}})");
    EXPECT_EQ(dark.Get(ColorTokens::BadgeText), kWhite);

    const auto bad = Resolve(R"({"colors": {"shadow": "auto"}})");
    EXPECT_TRUE(HasIssue(bad.issues, "/colors/shadow", Severity::Error)) << "auto is only for text";
}

TEST(Theme, LightAndDarkOverridesWinOverSharedColours)
{
    const char* json = R"({
        "colors": {"textPrimary": "#111111", "cardBackground": "#EEEEEE"},
        "dark": {"colors": {"textPrimary": "#EEEEEE", "cardBackground": "#111111"}}
    })";
    EXPECT_EQ(Resolve(json, false).Get(ColorTokens::TextPrimary), *ParseHexColor("#111111"));
    EXPECT_EQ(Resolve(json, true).Get(ColorTokens::TextPrimary), *ParseHexColor("#EEEEEE"));
}

TEST(Theme, LoopsAreReportedAndFallBack)
{
    const auto theme = Resolve(R"({"colors": {"cardHover": "{cardPressed}", "cardPressed": "{cardHover}"}})");
    EXPECT_GE(Errors(theme.issues), 1);
    const auto defaults = Resolve("{}");
    EXPECT_EQ(theme.Get(ColorTokens::CardHover), defaults.Get(ColorTokens::CardHover));
    EXPECT_EQ(theme.Get(ColorTokens::CardPressed), defaults.Get(ColorTokens::CardPressed));
}

TEST(Theme, BadSpecsAreReportedAtTheirPath)
{
    const auto theme = Resolve(R"({
        "colors": {"cardBorder": "#12", "overlayBorder": "{nope}", "scrollbar": "blue", "closeButton": "system:pink"},
        "dark": {"colors": {"textSecondary": "{textPrimary}@150"}}
    })");
    EXPECT_TRUE(HasIssue(theme.issues, "/colors/cardBorder", Severity::Error));
    EXPECT_TRUE(HasIssue(theme.issues, "/colors/overlayBorder", Severity::Error));
    EXPECT_TRUE(HasIssue(theme.issues, "/colors/scrollbar", Severity::Error));
    EXPECT_TRUE(HasIssue(theme.issues, "/colors/closeButton", Severity::Error));
    EXPECT_TRUE(HasIssue(theme.issues, "/dark/colors/textSecondary", Severity::Error));
    EXPECT_EQ(theme.Get(ColorTokens::Scrollbar), Resolve("{}").Get(ColorTokens::Scrollbar)) << "default used";
}

TEST(Theme, LowContrastIsAWarning)
{
    const auto theme = Resolve(R"({"colors": {"textPrimary": "#555555", "cardBackground": "#444444",
                                               "overlayBackground": "#444444"}})");
    EXPECT_TRUE(HasIssue(theme.issues, "/colors/textPrimary", Severity::Warning));
    EXPECT_EQ(Errors(theme.issues), 0);
}

TEST(Theme, HighContrastUsesSystemColours)
{
    SystemColors system       = System();
    system.highContrast       = true;
    system.highContrastColors = {{"window", {0, 0, 0, 255}},
                                 {"windowText", {255, 255, 255, 255}},
                                 {"highlight", {26, 235, 255, 255}},
                                 {"highlightText", {0, 0, 0, 255}}};
    const auto theme = ResolveTheme(ParseTheme(Parse(R"({"colors": {"textPrimary": "#FF00FF"}})")), true, system);
    EXPECT_TRUE(theme.highContrast);
    EXPECT_EQ(theme.Get(ColorTokens::TextPrimary), kWhite) << "the theme's colour is overridden";
    EXPECT_EQ(theme.Get(ColorTokens::CardSelected), (Color{26, 235, 255, 255}));
    EXPECT_EQ(theme.backdrop.type, BackdropType::Solid);
}

TEST(Theme, ParsesEverySectionAndReportsBadFields)
{
    std::vector<ValidationIssue> issues;
    const auto theme = ParseTheme(Parse(R"({
        "name": "neon", "displayName": "Neon",
        "backdrop": {"type": "acrylic", "tintOpacity": 0.5, "blur": 999, "imageFit": "stretch"},
        "shape": {"cardRadius": 12, "spacingScale": 1.5},
        "typography": {"fontFamily": "Cascadia Code", "title": {"size": 16, "weight": 700}},
        "motion": {"open": "scale", "durationMs": 220, "easing": "bouncy"},
        "perAppAccent": false,
        "sparkles": true
    })"),
                                  &issues);
    EXPECT_EQ(theme.name, "neon");
    EXPECT_EQ(theme.backdrop.type, BackdropType::Acrylic);
    EXPECT_DOUBLE_EQ(theme.backdrop.tintOpacity, 0.5);
    EXPECT_DOUBLE_EQ(theme.backdrop.blur, 30) << "out of range: default kept";
    EXPECT_DOUBLE_EQ(theme.shape.cardRadius, 12);
    EXPECT_EQ(theme.typography.fontFamily, "Cascadia Code");
    EXPECT_EQ(theme.typography.title.weight, 700);
    EXPECT_EQ(theme.motion.open, Animation::Scale);
    EXPECT_EQ(theme.motion.durationMs, 220);
    EXPECT_EQ(theme.motion.easing, "decelerate") << "bad easing: default kept";
    EXPECT_FALSE(theme.perAppAccent);
    EXPECT_TRUE(HasIssue(issues, "/backdrop/blur", Severity::Error));
    EXPECT_TRUE(HasIssue(issues, "/backdrop/imageFit", Severity::Error));
    EXPECT_TRUE(HasIssue(issues, "/motion/easing", Severity::Error));
    EXPECT_TRUE(HasIssue(issues, "/sparkles", Severity::Warning));
}

TEST(Theme, RoundTripsThroughJson)
{
    const auto original = ParseTheme(Parse(R"({
        "name": "t", "displayName": "T", "basedOn": "dark",
        "colors": {"textPrimary": "#ABCDEF"}, "dark": {"colors": {"cardBackground": "#000000"}},
        "backdrop": {"type": "image", "image": "C:/wall.png"}, "motion": {"open": "slide"}
    })"));
    std::vector<ValidationIssue> issues;
    const auto copy = ParseTheme(ThemeToJson(original), &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(copy.colors, original.colors);
    EXPECT_EQ(copy.darkColors, original.darkColors);
    EXPECT_EQ(copy.backdrop.type, BackdropType::Image);
    EXPECT_EQ(copy.backdrop.image, "C:/wall.png");
    EXPECT_EQ(copy.motion.open, Animation::Slide);
    EXPECT_EQ(copy.basedOn, "dark");
}

TEST(Theme, BackdropCanBeNothingAtAll)
{
    std::vector<ValidationIssue> issues;
    const auto none = ParseTheme(Parse(R"({"backdrop": {"type": "none"}})"), &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(none.backdrop.type, BackdropType::None);
    EXPECT_EQ(ParseTheme(ThemeToJson(none)).backdrop.type, BackdropType::None);
    EXPECT_TRUE(IsInvisible(none.backdrop)) << "whatever its tint";

    const auto clear = ParseTheme(Parse(R"({"backdrop": {"type": "transparent", "tintOpacity": 0}})"));
    EXPECT_TRUE(IsInvisible(clear.backdrop));
    const auto tinted = ParseTheme(Parse(R"({"backdrop": {"type": "transparent", "tintOpacity": 0.1}})"));
    EXPECT_FALSE(IsInvisible(tinted.backdrop));
    const auto mica = ParseTheme(Parse(R"({"backdrop": {"type": "mica", "tintOpacity": 0}})"));
    EXPECT_FALSE(IsInvisible(mica.backdrop)) << "the material shows without a tint";
}

TEST(Theme, BasedOnMergesFieldByField)
{
    const Json base = Parse(
        R"({"colors": {"textPrimary": "#FFFFFF", "cardBackground": "#202020"}, "shape": {"cardRadius": 4, "overlayRadius": 10}})");
    const Json derived = Parse(R"({"colors": {"cardBackground": "#300030"}, "shape": {"cardRadius": 12}})");
    const auto theme   = ParseTheme(MergeJson(base, derived));
    EXPECT_EQ(theme.colors.at("textPrimary"), "#FFFFFF") << "inherited";
    EXPECT_EQ(theme.colors.at("cardBackground"), "#300030") << "overridden";
    EXPECT_DOUBLE_EQ(theme.shape.cardRadius, 12);
    EXPECT_DOUBLE_EQ(theme.shape.overlayRadius, 10);
}

TEST(Theme, SystemColoursCanBeRead)
{
    const SystemColors system = QuerySystemColors();
    EXPECT_EQ(system.accent.a, 255);
    EXPECT_FALSE(system.highContrastColors.empty());
}

TEST(ScaleTypography, GrowsEveryStyleWithinWindowsRange)
{
    Typography typography;
    const double title = typography.title.size;
    ScaleTypography(typography, 1.5);
    EXPECT_DOUBLE_EQ(typography.title.size, title * 1.5);
    Typography huge;
    ScaleTypography(huge, 9);
    EXPECT_DOUBLE_EQ(huge.title.size, title * 2.25) << "Windows' largest text size";
    Typography small;
    ScaleTypography(small, 0.5);
    EXPECT_DOUBLE_EQ(small.title.size, title);
}

TEST(ThemeFidelity, EveryFieldIsDrawn)
{
    // Every field is drawn now, the last ones being (shadows, effects, backgrounds, scrollbar).
    EXPECT_TRUE(NotUsedYetThemeFields().empty());
    for (const char* field : {"/shape/shadowDepth", "/colors/scrollbar", "/dark/colors/shadow", "/backdrop/blur",
                              "/motion/springStiffness", "/motion/animateSelection"})
        EXPECT_TRUE(IsThemeFieldUsed(field)) << field;
    const std::string schema = ThemeJsonSchema().dump();
    EXPECT_EQ(schema.find("Not used yet"), std::string::npos);
}

TEST(ThemeFidelity, EffectsIconStyleAndFocusAreRead)
{
    std::vector<ValidationIssue> issues;
    const auto theme = ParseTheme(Parse(R"({"iconStyle": "monochrome", "shape": {"focusThickness": 3},
        "motion": {"selection": "slide", "hover": "lift", "springStiffness": 600}})"),
                                  &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(theme.iconStyle, IconStyle::Monochrome);
    EXPECT_EQ(theme.motion.selection, SelectionEffect::Slide);
    EXPECT_EQ(theme.motion.hover, HoverEffect::Lift);
    EXPECT_DOUBLE_EQ(theme.shape.focusThickness, 3);
    const auto again = ParseTheme(ThemeToJson(theme));
    EXPECT_EQ(again.motion.selection, SelectionEffect::Slide);
    EXPECT_EQ(again.iconStyle, IconStyle::Monochrome);

    const auto resolved = ResolveTheme(theme, true, System());
    EXPECT_EQ(resolved.Get(ColorTokens::FocusOutline), resolved.Get(ColorTokens::TextPrimary));
    EXPECT_EQ(ParseTheme(Json::object()).motion.hover, HoverEffect::Tint) << "today's hover stays the default";
}

TEST(ThemeFidelity, OldImageBackdropBecomesABackground)
{
    const auto theme = ParseTheme(Parse(
        R"({"backdrop": {"type": "image", "image": "C:/x.png", "imageFit": "tile", "imageOpacity": 0.5, "blur": 8}})"));
    EXPECT_EQ(theme.background.kind, BackgroundKind::Image);
    EXPECT_EQ(theme.background.source, "C:/x.png");
    EXPECT_EQ(theme.background.fit, BackgroundFit::Tile);
    EXPECT_DOUBLE_EQ(theme.background.opacity, 0.5);
    EXPECT_DOUBLE_EQ(theme.background.blur, 8);
    const auto sharp = ParseTheme(Parse(R"({"backdrop": {"type": "image", "image": "C:/x.png"}})"));
    EXPECT_DOUBLE_EQ(sharp.background.blur, 0) << "the old default blur of 30 isn't applied unless written";
}
