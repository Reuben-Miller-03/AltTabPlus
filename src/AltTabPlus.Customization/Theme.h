#pragma once

#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"
#include "Background.h"
#include "Color.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;
    using Settings::ValidationIssue;

    // Colour token names. The UI binds only to these.
    namespace ColorTokens
    {
        inline constexpr std::string_view OverlayBackground = "overlayBackground";
        inline constexpr std::string_view OverlayBorder     = "overlayBorder";
        inline constexpr std::string_view CardBackground    = "cardBackground";
        inline constexpr std::string_view CardHover         = "cardHover";
        inline constexpr std::string_view CardSelected      = "cardSelected";
        inline constexpr std::string_view CardPressed       = "cardPressed";
        inline constexpr std::string_view CardBorder        = "cardBorder";
        inline constexpr std::string_view SelectedOutline   = "selectedOutline";
        inline constexpr std::string_view TextPrimary       = "textPrimary";
        inline constexpr std::string_view TextSecondary     = "textSecondary";
        inline constexpr std::string_view SearchBackground  = "searchBackground";
        inline constexpr std::string_view SearchText        = "searchText";
        inline constexpr std::string_view SearchPlaceholder = "searchPlaceholder";
        inline constexpr std::string_view MatchHighlight    = "matchHighlight";
        inline constexpr std::string_view BadgeBackground   = "badgeBackground";
        inline constexpr std::string_view BadgeText         = "badgeText";
        inline constexpr std::string_view HintBackground    = "hintBackground";
        inline constexpr std::string_view HintText          = "hintText";
        inline constexpr std::string_view CloseButton       = "closeButton";
        inline constexpr std::string_view Scrollbar         = "scrollbar";
        inline constexpr std::string_view Shadow            = "shadow";
        inline constexpr std::string_view FocusOutline      = "focusOutline";
    }

    const std::vector<std::string_view>& AllColorTokens();

    // Text drawn on a background: used for "auto" colours and contrast checks.
    struct TextPair
    {
        std::string_view text;
        std::string_view background;
        bool checkContrast = true; // placeholders are exempt from WCAG contrast
    };
    const std::vector<TextPair>& TextPairs();

    enum class BackdropType
    {
        Mica,
        MicaAlt,
        Acrylic,
        Solid,
        Transparent,
        Image,
        None, // nothing behind the cards at all
    };

    struct Backdrop
    {
        BackdropType type  = BackdropType::Mica;
        std::string tint   = "{overlayBackground}"; // colour spec
        double tintOpacity = 0.8;
        double luminosity  = 0.9;
        // The "image" type (older files): a picture over a solid tint. Read into the theme's
        // `background` when it doesn't have one; `blur` is that picture's blur (Mica and Acrylic
        // blur with Windows' own amount, which can't be changed).
        double blur = 30;
        std::string image;             // path for BackdropType::Image
        std::string imageFit = "fill"; // fill | fit | tile | center
        double imageOpacity  = 1.0;
    };

    // True when nothing of the window itself may show: no backdrop, or a see-through one without tint.
    bool IsInvisible(const Backdrop& backdrop) noexcept;

    struct Shape
    {
        double overlayRadius   = 8;
        double cardRadius      = 6;
        double thumbnailRadius = 4;
        double searchRadius    = 4;
        double borderThickness = 1;
        double shadowDepth     = 16; // card shadow: blur shadowDepth/2, drop shadowDepth/8 (0 = none)
        double spacingScale    = 1.0;
        double focusThickness  = 2; // the focusOutline ring (text box with the keyboard focus)
    };

    struct TextStyle
    {
        double size = 14;
        int weight  = 400;
    };

    struct Typography
    {
        std::string fontFamily = "Segoe UI Variable";
        TextStyle title{14, 600};
        TextStyle appName{12, 400};
        TextStyle search{16, 400};
        TextStyle hint{11, 700};
    };

    enum class Animation
    {
        None,
        Fade,
        Scale,
        Slide,
    };

    // How the selection is shown beyond its colours.
    enum class SelectionEffect
    {
        None,  // the selected card's own outline
        Slide, // one outline that glides between cards (springStiffness)
        Grow,  // the selected card grows a little
        Glow,  // a soft halo in selectedOutline
    };

    enum class HoverEffect
    {
        None,
        Lift, // the card rises a little
        Tint, // cardHover
    };

    enum class IconStyle
    {
        App,        // the app's own icon
        Monochrome, // tinted with textSecondary
    };

    struct Motion
    {
        Animation open            = Animation::Fade;
        Animation close           = Animation::Fade;
        int durationMs            = 150;
        std::string easing        = "decelerate"; // linear | accelerate | decelerate | standard | spring
        SelectionEffect selection = SelectionEffect::None;
        HoverEffect hover         = HoverEffect::Tint;
        bool animateSelection     = true; // selection and hover effects move (false: they jump)
        double springStiffness    = 300;  // the slide's spring (higher is snappier)
    };

    // A theme as written in a JSON file (after "basedOn" inheritance has been merged in).
    // Colours are kept as specs and resolved later, because they depend on light/dark mode
    // and the Windows accent colour.
    struct ThemeDocument
    {
        std::string name;
        std::string displayName;
        std::string basedOn;
        std::map<std::string, std::string> colors;      // shared specs
        std::map<std::string, std::string> lightColors; // overrides in light mode
        std::map<std::string, std::string> darkColors;  // overrides in dark mode
        Backdrop backdrop;
        Shape shape;
        Typography typography;
        Motion motion;
        BackgroundSpec background; // the layer behind the cards (a layout may bring its own)
        IconStyle iconStyle = IconStyle::App;
        bool perAppAccent   = true; // tint cards with the app's icon colour
        // "auto" follows the light/dark choice; "light" or "dark" pins the theme to one mode
        // (e.g. a "Light" theme stays light when Windows is dark).
        std::string mode = "auto";
    };

    // Reads a theme. Invalid or unknown fields are reported (with JSON-pointer paths) and
    // the defaults kept, so a partly broken theme still works.
    ThemeDocument ParseTheme(const Json& json, std::vector<ValidationIssue>* issues = nullptr);
    Json ThemeToJson(const ThemeDocument& theme);
    // JSON Schema of theme files, generated from ParseTheme (for editor completion/validation).
    Json ThemeJsonSchema();

    // What the resolver needs from Windows (see QuerySystemColors).
    struct SystemColors
    {
        Color accent{0, 120, 215, 255};
        std::array<Color, 3> accentLight{{{66, 156, 227, 255}, {118, 185, 237, 255}, {166, 216, 255, 255}}};
        std::array<Color, 3> accentDark{{{0, 90, 158, 255}, {0, 66, 117, 255}, {0, 38, 66, 255}}};
        bool highContrast = false;
        // High contrast palette (GetSysColor): window, windowText, highlight, highlightText,
        // buttonFace, buttonText, grayText, hotlight.
        std::map<std::string, Color> highContrastColors;
    };

    // Windows' "Text size" accessibility setting (1.0–2.25): every text style grows by it, and the
    // layout engine sizes card text from these styles, so cards make room for it.
    void ScaleTypography(Typography& typography, double factor) noexcept;

    // Theme fields the loader accepts but the switcher doesn't draw yet, as JSON pointers
    // ("/shape/shadowDepth", "/colors/shadow"). The schema and the theme editor mark them "not
    // used yet", so no file promises something the switcher doesn't do. Empty at the moment;
    // kept so a future field can be accepted before it's drawn.
    const std::vector<std::string_view>& NotUsedYetThemeFields();
    bool IsThemeFieldUsed(std::string_view pointer);
    inline constexpr std::string_view kNotUsedYet = "Not used yet: accepted, but the switcher doesn't draw it.";

    // The Windows accent palette and high contrast state, read from the system.
    SystemColors QuerySystemColors();

    struct ResolvedTheme
    {
        std::string name;
        bool dark         = true;
        bool highContrast = false;
        std::map<std::string, Color, std::less<>> colors; // every token in AllColorTokens()
        Color backdropTint;
        Backdrop backdrop;
        Shape shape;
        Typography typography;
        Motion motion;
        IconStyle iconStyle = IconStyle::App;
        bool perAppAccent   = true;
        SystemColors system; // for colour specs resolved later (backgrounds)
        BackgroundSpec backgroundSpec;
        // Filled in by whoever can read files (EngineCore::LoadAppearance): the theme's background,
        // and layouts' own backgrounds by layout name (a null entry: that layout has none).
        std::shared_ptr<const ResolvedBackground> background;
        std::map<std::string, std::shared_ptr<const ResolvedBackground>, std::less<>> layoutBackgrounds;
        std::vector<ValidationIssue> issues; // bad specs, cycles, low contrast

        Color Get(std::string_view token) const;
        // The background to draw under `layout`: its own, else the theme's (null: none).
        const ResolvedBackground* BackgroundFor(std::string_view layoutName) const;
    };

    // One colour spec ("#hex", "transparent", "system:accent…", "{token}@NN") against a resolved
    // theme. nullopt (and `error`) if it can't be read. "auto" isn't allowed here.
    std::optional<Color> ResolveColorSpec(std::string_view spec, const ResolvedTheme& theme, std::string* error);

    // Resolves every colour token for light or dark mode:
    //   "#RRGGBB[AA]"               literal
    //   "system:accent[Light1-3|Dark1-3]"   Windows accent palette
    //   "{token}" or "{token}@NN"   another token, optionally at NN% opacity
    //   "auto"                      black or white, whichever reads best on this text's background
    //   "transparent"
    // Missing or broken tokens fall back to the built-in palette for that mode; loops are
    // reported. Text whose contrast is below WCAG AA gets a warning. In high contrast mode
    // the system colours replace the theme's.
    ResolvedTheme ResolveTheme(const ThemeDocument& theme, bool dark, const SystemColors& system);
}
