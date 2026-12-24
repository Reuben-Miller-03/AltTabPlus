#include "Theme.h"

#include <Windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <set>

#include "JsonReader.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace AltTabPlus::Customization
{
    namespace
    {
        using Severity = ValidationIssue::Severity;

        // Windows 11-style defaults. Every token resolves to something even if a theme
        // defines nothing.
        const std::map<std::string, std::string, std::less<>>& DefaultPalette(bool dark)
        {
            static const std::map<std::string, std::string, std::less<>> darkPalette = {
                {"overlayBackground", "#202020CC"},
                {"overlayBorder", "#FFFFFF1F"},
                {"cardBackground", "#FFFFFF0F"},
                {"cardHover", "#FFFFFF1A"},
                {"cardSelected", "#FFFFFF26"},
                {"cardPressed", "#FFFFFF0A"},
                {"cardBorder", "#FFFFFF14"},
                {"selectedOutline", "system:accentLight2"},
                {"textPrimary", "#FFFFFF"},
                {"textSecondary", "#FFFFFFB3"},
                {"searchBackground", "#FFFFFF0F"},
                {"searchText", "{textPrimary}"},
                {"searchPlaceholder", "#FFFFFF8A"},
                {"matchHighlight", "system:accentLight2"},
                {"badgeBackground", "system:accent"},
                {"badgeText", "auto"},
                {"hintBackground", "system:accentLight1"},
                {"hintText", "auto"},
                {"closeButton", "#C42B1C"},
                {"scrollbar", "#FFFFFF8A"},
                {"shadow", "#00000066"},
                {"focusOutline", "{textPrimary}"},
            };
            static const std::map<std::string, std::string, std::less<>> lightPalette = {
                {"overlayBackground", "#F3F3F3CC"},
                {"overlayBorder", "#0000000F"},
                {"cardBackground", "#FFFFFFB3"},
                {"cardHover", "#F9F9F980"},
                {"cardSelected", "#FFFFFF"},
                {"cardPressed", "#F9F9F94D"},
                {"cardBorder", "#0000000F"},
                {"selectedOutline", "system:accentDark1"},
                {"textPrimary", "#1A1A1A"},
                {"textSecondary", "#000000A3"},
                {"searchBackground", "#FFFFFFB3"},
                {"searchText", "{textPrimary}"},
                {"searchPlaceholder", "#0000008A"},
                {"matchHighlight", "system:accentDark1"},
                {"badgeBackground", "system:accent"},
                {"badgeText", "auto"},
                {"hintBackground", "system:accentDark1"},
                {"hintText", "auto"},
                {"closeButton", "#C42B1C"},
                {"scrollbar", "#0000008A"},
                {"shadow", "#00000029"},
                {"focusOutline", "{textPrimary}"},
            };
            return dark ? darkPalette : lightPalette;
        }

        std::string Trim(std::string_view text)
        {
            const auto first = text.find_first_not_of(" \t");
            if (first == std::string_view::npos)
            {
                return {};
            }
            const auto last = text.find_last_not_of(" \t");
            return std::string(text.substr(first, last - first + 1));
        }

        // Resolves colour specs for one mode, with memoisation and loop detection.
        class Resolver
        {
        public:
            Resolver(const ThemeDocument& theme, bool dark, const SystemColors& system,
                     std::vector<ValidationIssue>& issues)
                : m_theme(theme), m_dark(dark), m_system(system), m_issues(issues)
            {
            }

            Color Token(std::string_view name)
            {
                if (auto found = m_done.find(name); found != m_done.end())
                {
                    return found->second;
                }
                const std::string key(name);
                if (m_visiting.count(key))
                {
                    m_issues.push_back({Severity::Error, m_paths[key], "Colour \"" + key + "\" refers back to itself"});
                    m_failed.insert(key);
                    return Fallback(key);
                }
                m_visiting.insert(key);
                const auto [spec, path] = SpecFor(key);
                m_paths[key]            = path;
                Color color;
                if (auto resolved = TrySpec(key, spec, path))
                {
                    color = *resolved;
                }
                else
                {
                    color = Fallback(key);
                }
                m_visiting.erase(key);
                if (m_failed.count(key))
                {
                    color = Fallback(key);
                }
                m_done[key] = color;
                return color;
            }

            Color BackgroundBehindText(std::string_view background)
            {
                // Translucent backgrounds sit on the overlay; treat the overlay as opaque.
                const Color overlay = WithAlpha(Token(ColorTokens::OverlayBackground), 255);
                if (background == ColorTokens::OverlayBackground)
                {
                    return overlay;
                }
                return Composite(Token(background), overlay);
            }

            Color Spec(const std::string& key, std::string_view spec, const std::string& path)
            {
                if (auto color = TrySpec(key, spec, path))
                {
                    return *color;
                }
                return Fallback(key);
            }

        private:
            std::pair<std::string, std::string> SpecFor(const std::string& key) const
            {
                const auto& modeColors = m_dark ? m_theme.darkColors : m_theme.lightColors;
                if (auto found = modeColors.find(key); found != modeColors.end())
                {
                    return {found->second, std::string(m_dark ? "/dark" : "/light") + "/colors/" + key};
                }
                if (auto found = m_theme.colors.find(key); found != m_theme.colors.end())
                {
                    return {found->second, "/colors/" + key};
                }
                const auto& palette = DefaultPalette(m_dark);
                auto found          = palette.find(key);
                return {found != palette.end() ? found->second : "#FF00FF", "(built-in)/" + key};
            }

            std::optional<Color> TrySpec(const std::string& key, std::string_view rawSpec, const std::string& path)
            {
                const std::string spec = Trim(rawSpec);
                const auto fail        = [&](std::string message) -> std::optional<Color>
                {
                    m_issues.push_back({Severity::Error, path, std::move(message)});
                    return std::nullopt;
                };

                if (spec.empty())
                {
                    return fail("Colour is empty");
                }
                if (spec[0] == '#')
                {
                    if (auto color = ParseHexColor(spec))
                    {
                        return color;
                    }
                    return fail("\"" + spec + "\" isn't a colour; use #RRGGBB or #RRGGBBAA");
                }
                if (spec == "transparent")
                {
                    return Color{0, 0, 0, 0};
                }
                if (spec.starts_with("system:"))
                {
                    const std::string_view which = std::string_view(spec).substr(7);
                    if (which == "accent")
                        return m_system.accent;
                    for (int i = 1; i <= 3; ++i)
                    {
                        if (which == "accentLight" + std::to_string(i))
                            return m_system.accentLight[i - 1];
                        if (which == "accentDark" + std::to_string(i))
                            return m_system.accentDark[i - 1];
                    }
                    return fail("Unknown system colour \"" + spec + "\"");
                }
                if (spec == "auto")
                {
                    for (const auto& pair : TextPairs())
                    {
                        if (pair.text == key)
                        {
                            return BestTextColor(BackgroundBehindText(pair.background));
                        }
                    }
                    return fail("\"auto\" only works for text colours");
                }
                if (spec[0] == '{')
                {
                    const auto close = spec.find('}');
                    if (close == std::string::npos)
                    {
                        return fail("Missing } in \"" + spec + "\"");
                    }
                    const std::string target = spec.substr(1, close - 1);
                    bool known               = false;
                    for (auto token : AllColorTokens())
                    {
                        known |= token == target;
                    }
                    if (!known)
                    {
                        return fail("Unknown colour \"" + target + "\"");
                    }
                    Color color = Token(target);
                    if (m_failed.count(target) && m_visiting.count(target))
                    {
                        m_failed.insert(key);
                    }
                    const std::string rest = spec.substr(close + 1);
                    if (!rest.empty())
                    {
                        int percent             = -1;
                        const char* digitsBegin = rest.data() + 1;
                        const char* digitsEnd   = rest.data() + rest.size();
                        const auto [end, ec]    = std::from_chars(digitsBegin, digitsEnd, percent);
                        if (rest[0] != '@' || ec != std::errc() || end != digitsEnd || percent < 0 || percent > 100)
                        {
                            return fail("Use {token}@NN for NN% opacity, e.g. {textPrimary}@60");
                        }
                        color.a = static_cast<std::uint8_t>(std::lround(color.a * percent / 100.0));
                    }
                    return color;
                }
                return fail("\"" + spec + "\" isn't a colour, token reference, system colour or \"auto\"");
            }

            Color Fallback(const std::string& key)
            {
                // Resolve the built-in palette entry on its own (it never refers to user tokens
                // that could be broken, except through {textPrimary}, which is safe).
                const auto& palette = DefaultPalette(m_dark);
                auto found          = palette.find(key);
                if (found == palette.end())
                {
                    return Color{255, 0, 255, 255};
                }
                const std::string& spec = found->second;
                if (spec == "auto")
                {
                    for (const auto& pair : TextPairs())
                    {
                        if (pair.text == key)
                        {
                            return BestTextColor(WithAlpha(m_system.accent, 255));
                        }
                    }
                }
                if (spec[0] == '#')
                {
                    return ParseHexColor(spec).value_or(Color{});
                }
                if (spec == "system:accent")
                    return m_system.accent;
                if (spec == "system:accentLight1")
                    return m_system.accentLight[0];
                if (spec == "system:accentLight2")
                    return m_system.accentLight[1];
                if (spec == "system:accentDark1")
                    return m_system.accentDark[0];
                return ParseHexColor(palette.at("textPrimary")).value_or(Color{});
            }

            const ThemeDocument& m_theme;
            bool m_dark;
            const SystemColors& m_system;
            std::vector<ValidationIssue>& m_issues;
            std::map<std::string, Color, std::less<>> m_done;
            std::set<std::string> m_visiting;
            std::set<std::string> m_failed;
            std::map<std::string, std::string> m_paths;
        };

        void ApplyHighContrast(ResolvedTheme& resolved, const SystemColors& system)
        {
            const auto sys = [&](const char* name, Color fallback)
            {
                auto found = system.highContrastColors.find(name);
                return found != system.highContrastColors.end() ? found->second : fallback;
            };
            const Color window        = sys("window", kBlack);
            const Color windowText    = sys("windowText", kWhite);
            const Color highlight     = sys("highlight", Color{26, 235, 255, 255});
            const Color highlightText = sys("highlightText", kBlack);
            const Color buttonFace    = sys("buttonFace", kBlack);
            const Color grayText      = sys("grayText", Color{63, 242, 63, 255});
            const Color hotlight      = sys("hotlight", Color{255, 255, 0, 255});
            auto& c                   = resolved.colors;
            c["overlayBackground"]    = window;
            c["overlayBorder"]        = windowText;
            c["cardBackground"]       = buttonFace;
            c["cardHover"]            = buttonFace;
            c["cardSelected"]         = highlight;
            c["cardPressed"]          = highlight;
            c["cardBorder"]           = windowText;
            c["selectedOutline"]      = highlight;
            c["textPrimary"]          = windowText;
            c["textSecondary"]        = windowText;
            c["searchBackground"]     = window;
            c["searchText"]           = windowText;
            c["searchPlaceholder"]    = grayText;
            c["matchHighlight"]       = hotlight;
            c["badgeBackground"]      = highlight;
            c["badgeText"]            = highlightText;
            c["hintBackground"]       = highlight;
            c["hintText"]             = highlightText;
            c["closeButton"]          = windowText;
            c["scrollbar"]            = windowText;
            c["shadow"]               = Color{0, 0, 0, 0};
            c["focusOutline"]         = windowText;
            resolved.backdrop.type    = BackdropType::Solid;
            resolved.backdropTint     = window;
            resolved.perAppAccent     = false;
        }
    }

    const std::vector<std::string_view>& AllColorTokens()
    {
        static const std::vector<std::string_view> tokens = {
            ColorTokens::OverlayBackground, ColorTokens::OverlayBorder,    ColorTokens::CardBackground,
            ColorTokens::CardHover,         ColorTokens::CardSelected,     ColorTokens::CardPressed,
            ColorTokens::CardBorder,        ColorTokens::SelectedOutline,  ColorTokens::TextPrimary,
            ColorTokens::TextSecondary,     ColorTokens::SearchBackground, ColorTokens::SearchText,
            ColorTokens::SearchPlaceholder, ColorTokens::MatchHighlight,   ColorTokens::BadgeBackground,
            ColorTokens::BadgeText,         ColorTokens::HintBackground,   ColorTokens::HintText,
            ColorTokens::CloseButton,       ColorTokens::Scrollbar,        ColorTokens::Shadow,
            ColorTokens::FocusOutline,
        };
        return tokens;
    }

    const std::vector<TextPair>& TextPairs()
    {
        static const std::vector<TextPair> pairs = {
            {ColorTokens::TextPrimary, ColorTokens::CardBackground, true},
            {ColorTokens::TextSecondary, ColorTokens::CardBackground, true},
            {ColorTokens::SearchText, ColorTokens::SearchBackground, true},
            {ColorTokens::SearchPlaceholder, ColorTokens::SearchBackground, false},
            {ColorTokens::BadgeText, ColorTokens::BadgeBackground, true},
            {ColorTokens::HintText, ColorTokens::HintBackground, true},
        };
        return pairs;
    }

    Color ResolvedTheme::Get(std::string_view token) const
    {
        auto found = colors.find(token);
        return found != colors.end() ? found->second : Color{255, 0, 255, 255};
    }

    const ResolvedBackground* ResolvedTheme::BackgroundFor(std::string_view layoutName) const
    {
        if (auto found = layoutBackgrounds.find(layoutName); found != layoutBackgrounds.end())
            return found->second.get();
        return background.get();
    }

    std::optional<Color> ResolveColorSpec(std::string_view rawSpec, const ResolvedTheme& theme, std::string* error)
    {
        const std::string spec = Trim(rawSpec);
        const auto fail        = [&](std::string message) -> std::optional<Color>
        {
            if (error)
                *error = std::move(message);
            return std::nullopt;
        };
        if (spec.empty())
            return fail("Colour is empty");
        if (spec == "transparent")
            return Color{0, 0, 0, 0};
        if (spec[0] == '#')
        {
            if (auto color = ParseHexColor(spec))
                return color;
            return fail("\"" + spec + "\" isn't a colour; use #RRGGBB or #RRGGBBAA");
        }
        if (spec.starts_with("system:"))
        {
            const std::string_view which = std::string_view(spec).substr(7);
            if (which == "accent")
                return theme.system.accent;
            for (int i = 1; i <= 3; ++i)
            {
                if (which == "accentLight" + std::to_string(i))
                    return theme.system.accentLight[i - 1];
                if (which == "accentDark" + std::to_string(i))
                    return theme.system.accentDark[i - 1];
            }
            return fail("Unknown system colour \"" + spec + "\"");
        }
        if (spec[0] == '{')
        {
            const auto close = spec.find('}');
            if (close == std::string::npos)
                return fail("Missing } in \"" + spec + "\"");
            const auto found = theme.colors.find(std::string_view(spec).substr(1, close - 1));
            if (found == theme.colors.end())
                return fail("Unknown colour \"" + spec.substr(1, close - 1) + "\"");
            Color color            = found->second;
            const std::string rest = spec.substr(close + 1);
            if (!rest.empty())
            {
                int percent          = -1;
                const auto [end, ec] = std::from_chars(rest.data() + 1, rest.data() + rest.size(), percent);
                if (rest[0] != '@' || ec != std::errc() || end != rest.data() + rest.size() || percent < 0 ||
                    percent > 100)
                    return fail("Use {token}@NN for NN% opacity, e.g. {textPrimary}@60");
                color.a = static_cast<std::uint8_t>(std::lround(color.a * percent / 100.0));
            }
            return color;
        }
        return fail("\"" + spec + "\" isn't a colour, token reference or system colour");
    }

    // ---- Parse / serialise --------------------------------------------------------------------

    namespace
    {
        ThemeDocument ParseThemeWith(const Json& json, JsonReader& read);
    }

    const std::vector<std::string_view>& NotUsedYetThemeFields()
    {
        static const std::vector<std::string_view> fields = {};
        return fields;
    }

    bool IsThemeFieldUsed(std::string_view pointer)
    {
        // Colours can also be per mode: "/light/colors/shadow" is the same field.
        for (std::string_view prefix : {"/light", "/dark"})
        {
            if (pointer.starts_with(prefix) && pointer.substr(prefix.size()).starts_with("/colors/"))
            {
                pointer.remove_prefix(prefix.size());
            }
        }
        const auto& unused = NotUsedYetThemeFields();
        return std::find(unused.begin(), unused.end(), pointer) == unused.end();
    }

    void ScaleTypography(Typography& typography, double factor) noexcept
    {
        factor = std::clamp(factor, 1.0, 2.25);
        for (TextStyle* style : {&typography.title, &typography.appName, &typography.search, &typography.hint})
            style->size *= factor;
    }

    ThemeDocument ParseTheme(const Json& json, std::vector<ValidationIssue>* issues)
    {
        JsonReader read(issues);
        return ParseThemeWith(json, read);
    }

    Json ThemeJsonSchema()
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        ParseThemeWith(Json::object(), read);
        return schema;
    }

    namespace
    {
        ThemeDocument ParseThemeWith(const Json& json, JsonReader& read)
        {
            ThemeDocument theme;
            if (!json.is_object())
            {
                read.Error("", "A theme must be a JSON object");
                return theme;
            }
            read.CheckKnownKeys(json, "",
                                {"$schema", "version", "name", "displayName", "basedOn", "colors", "light", "dark",
                                 "backdrop", "background", "shape", "typography", "motion", "perAppAccent", "mode",
                                 "iconStyle"});
            read.String(json, "name", "", theme.name);
            read.String(json, "displayName", "", theme.displayName);
            read.String(json, "basedOn", "", theme.basedOn);
            read.Bool(json, "perAppAccent", "", theme.perAppAccent);
            read.Enum(json, "iconStyle", "", theme.iconStyle,
                      {{"app", IconStyle::App}, {"monochrome", IconStyle::Monochrome}});
            read.Describe("/mode", Json{{"enum", {"auto", "light", "dark"}}});
            std::string mode = theme.mode;
            if (read.String(json, "mode", "", mode))
            {
                if (mode == "auto" || mode == "light" || mode == "dark")
                    theme.mode = mode;
                else
                    read.Error("/mode", "use \"auto\", \"light\" or \"dark\"");
            }

            const auto readColors =
                [&](const Json& object, const std::string& path, std::map<std::string, std::string>& out)
            {
                read.StringMap(object, "colors", path, out);
                if (read.RecordingSchema())
                {
                    Json properties = Json::object();
                    for (auto token : AllColorTokens())
                    {
                        std::string description =
                            "#RRGGBB, #RRGGBBAA, a system colour like \"accent\", or another token";
                        if (!IsThemeFieldUsed("/colors/" + std::string(token)))
                            description += ". " + std::string(kNotUsedYet);
                        properties[std::string(token)] = Json{{"type", "string"}, {"description", description}};
                    }
                    read.Describe(path + "/colors", Json{{"properties", properties}, {"additionalProperties", false}});
                }
                for (const auto& [name, spec] : out)
                {
                    bool known = false;
                    for (auto token : AllColorTokens())
                    {
                        known |= token == name;
                    }
                    if (!known)
                    {
                        read.Warning(path + "/colors/" + name, "Unknown colour \"" + name + "\" (ignored)");
                    }
                }
            };
            readColors(json, "", theme.colors);
            if (const Json* light = read.Object(json, "light", ""))
            {
                read.CheckKnownKeys(*light, "/light", {"colors"});
                readColors(*light, "/light", theme.lightColors);
            }
            if (const Json* dark = read.Object(json, "dark", ""))
            {
                read.CheckKnownKeys(*dark, "/dark", {"colors"});
                readColors(*dark, "/dark", theme.darkColors);
            }

            if (const Json* b = read.Object(json, "backdrop", ""))
            {
                const std::string p = "/backdrop";
                read.CheckKnownKeys(
                    *b, p, {"type", "tint", "tintOpacity", "luminosity", "blur", "image", "imageFit", "imageOpacity"});
                read.Enum(*b, "type", p, theme.backdrop.type,
                          {{"mica", BackdropType::Mica},
                           {"micaAlt", BackdropType::MicaAlt},
                           {"acrylic", BackdropType::Acrylic},
                           {"solid", BackdropType::Solid},
                           {"transparent", BackdropType::Transparent},
                           {"image", BackdropType::Image},
                           {"none", BackdropType::None}});
                read.String(*b, "tint", p, theme.backdrop.tint);
                read.Number(*b, "tintOpacity", p, theme.backdrop.tintOpacity, 0, 1);
                read.Number(*b, "luminosity", p, theme.backdrop.luminosity, 0, 1);
                read.Number(*b, "blur", p, theme.backdrop.blur, 0, 200);
                read.String(*b, "image", p, theme.backdrop.image);
                read.Describe(p + "/imageFit", Json{{"enum", {"fill", "fit", "tile", "center"}}});
                std::string fit = theme.backdrop.imageFit;
                if (read.String(*b, "imageFit", p, fit))
                {
                    if (fit == "fill" || fit == "fit" || fit == "tile" || fit == "center")
                        theme.backdrop.imageFit = fit;
                    else
                        read.Error(p + "/imageFit", "use \"fill\", \"fit\", \"tile\" or \"center\"");
                }
                read.Number(*b, "imageOpacity", p, theme.backdrop.imageOpacity, 0, 1);
                read.Describe(p + "/type",
                              Json{{"description", "\"transparent\" shows what's behind the switcher through the tint; "
                                                   "\"image\" is a solid tint with backdrop.image over it (newer "
                                                   "files use \"background\"); \"none\" shows only the "
                                                   "cards, with the desktop behind them."}});
                read.Describe(p + "/blur",
                              Json{{"description", "Blur of the \"image\" backdrop's picture. Mica and Acrylic use "
                                                   "Windows' own blur."}});
            }
            ParseBackground(json, "background", "", read, theme.background);
            // Older files: an "image" backdrop is a picture background over a solid tint.
            if (theme.backdrop.type == BackdropType::Image && theme.background.kind == BackgroundKind::None &&
                !theme.backdrop.image.empty())
            {
                theme.background.kind    = BackgroundKind::Image;
                theme.background.source  = theme.backdrop.image;
                theme.background.opacity = theme.backdrop.imageOpacity;
                const std::string& fit   = theme.backdrop.imageFit;
                theme.background.fit     = fit == "fit"      ? BackgroundFit::Fit
                                           : fit == "tile"   ? BackgroundFit::Tile
                                           : fit == "center" ? BackgroundFit::Center
                                                             : BackgroundFit::Fill;
                const Json& b            = json["backdrop"];
                theme.background.blur    = b.contains("blur") ? std::clamp(theme.backdrop.blur, 0.0, 100.0) : 0.0;
            }

            if (const Json* s = read.Object(json, "shape", ""))
            {
                const std::string p = "/shape";
                read.CheckKnownKeys(*s, p,
                                    {"overlayRadius", "cardRadius", "thumbnailRadius", "searchRadius",
                                     "borderThickness", "shadowDepth", "spacingScale", "focusThickness"});
                read.Number(*s, "overlayRadius", p, theme.shape.overlayRadius, 0, 64);
                read.Number(*s, "cardRadius", p, theme.shape.cardRadius, 0, 64);
                read.Number(*s, "thumbnailRadius", p, theme.shape.thumbnailRadius, 0, 64);
                read.Number(*s, "searchRadius", p, theme.shape.searchRadius, 0, 64);
                read.Number(*s, "borderThickness", p, theme.shape.borderThickness, 0, 8);
                read.Number(*s, "shadowDepth", p, theme.shape.shadowDepth, 0, 64);
                read.Number(*s, "spacingScale", p, theme.shape.spacingScale, 0.5, 2.0);
                read.Number(*s, "focusThickness", p, theme.shape.focusThickness, 0, 8);
                read.Describe(p + "/shadowDepth",
                              Json{{"description", "Card shadows in the shadow colour: blur shadowDepth/2, dropped "
                                                   "shadowDepth/8 (0 = none). Drawn when 60 cards or fewer show."}});
            }

            if (const Json* t = read.Object(json, "typography", ""))
            {
                const std::string p = "/typography";
                read.CheckKnownKeys(*t, p, {"fontFamily", "title", "appName", "search", "hint"});
                read.String(*t, "fontFamily", p, theme.typography.fontFamily);
                const auto style = [&](std::string_view key, TextStyle& out)
                {
                    if (const Json* o = read.Object(*t, key, p))
                    {
                        const std::string sp = p + "/" + std::string(key);
                        read.CheckKnownKeys(*o, sp, {"size", "weight"});
                        read.Number(*o, "size", sp, out.size, 6, 72);
                        read.Int(*o, "weight", sp, out.weight, 100, 900);
                    }
                };
                style("title", theme.typography.title);
                style("appName", theme.typography.appName);
                style("search", theme.typography.search);
                style("hint", theme.typography.hint);
            }

            if (const Json* m = read.Object(json, "motion", ""))
            {
                const std::string p = "/motion";
                read.CheckKnownKeys(*m, p,
                                    {"open", "close", "durationMs", "easing", "animateSelection", "springStiffness",
                                     "selection", "hover"});
                const std::initializer_list<std::pair<std::string_view, Animation>> animations = {
                    {"none", Animation::None},
                    {"fade", Animation::Fade},
                    {"scale", Animation::Scale},
                    {"slide", Animation::Slide}};
                read.Enum(*m, "open", p, theme.motion.open, animations);
                read.Enum(*m, "close", p, theme.motion.close, animations);
                read.Int(*m, "durationMs", p, theme.motion.durationMs, 0, 2000);
                read.Describe(p + "/easing",
                              Json{{"enum", {"linear", "accelerate", "decelerate", "standard", "spring"}}});
                std::string easing = theme.motion.easing;
                if (read.String(*m, "easing", p, easing))
                {
                    if (easing == "linear" || easing == "accelerate" || easing == "decelerate" ||
                        easing == "standard" || easing == "spring")
                        theme.motion.easing = easing;
                    else
                        read.Error(p + "/easing", "use linear, accelerate, decelerate, standard or spring");
                }
                read.Enum(*m, "selection", p, theme.motion.selection,
                          {{"none", SelectionEffect::None},
                           {"slide", SelectionEffect::Slide},
                           {"grow", SelectionEffect::Grow},
                           {"glow", SelectionEffect::Glow}});
                read.Enum(*m, "hover", p, theme.motion.hover,
                          {{"none", HoverEffect::None}, {"lift", HoverEffect::Lift}, {"tint", HoverEffect::Tint}});
                read.Bool(*m, "animateSelection", p, theme.motion.animateSelection);
                read.Describe(p + "/animateSelection",
                              Json{{"description", "Whether the selection and hover effects move (false: they jump). "
                                                   "Off under reduced motion."}});
                read.Number(*m, "springStiffness", p, theme.motion.springStiffness, 1, 5000);
                read.Describe(p + "/springStiffness",
                              Json{{"description", "The spring of the \"slide\" selection: higher is snappier."}});
            }
            for (const auto field : NotUsedYetThemeFields())
            {
                if (!field.starts_with("/colors/"))
                    read.Describe(std::string(field), Json{{"description", std::string(kNotUsedYet)}});
            }
            return theme;
        }
    }

    bool IsInvisible(const Backdrop& backdrop) noexcept
    {
        return backdrop.type == BackdropType::None ||
               (backdrop.type == BackdropType::Transparent && backdrop.tintOpacity <= 0);
    }

    Json ThemeToJson(const ThemeDocument& theme)
    {
        const auto backdropName = [](BackdropType type)
        {
            switch (type)
            {
            case BackdropType::Mica:        return "mica";
            case BackdropType::MicaAlt:     return "micaAlt";
            case BackdropType::Acrylic:     return "acrylic";
            case BackdropType::Solid:       return "solid";
            case BackdropType::Transparent: return "transparent";
            case BackdropType::Image:       return "image";
            case BackdropType::None:        return "none";
            }
            return "mica";
        };
        const auto animationName = [](Animation animation)
        {
            switch (animation)
            {
            case Animation::None:  return "none";
            case Animation::Fade:  return "fade";
            case Animation::Scale: return "scale";
            case Animation::Slide: return "slide";
            }
            return "fade";
        };
        const auto selectionName = [](SelectionEffect effect)
        {
            switch (effect)
            {
            case SelectionEffect::Slide: return "slide";
            case SelectionEffect::Grow:  return "grow";
            case SelectionEffect::Glow:  return "glow";
            default:                     return "none";
            }
        };
        const auto hoverName = [](HoverEffect effect)
        {
            switch (effect)
            {
            case HoverEffect::None: return "none";
            case HoverEffect::Lift: return "lift";
            default:                return "tint";
            }
        };
        const auto style = [](const TextStyle& s) { return Json{{"size", s.size}, {"weight", s.weight}}; };

        Json json;
        json["version"]     = 1;
        json["name"]        = theme.name;
        json["displayName"] = theme.displayName;
        if (!theme.basedOn.empty())
            json["basedOn"] = theme.basedOn;
        json["colors"] = Json::object();
        for (const auto& [k, v] : theme.colors)
            json["colors"][k] = v;
        if (!theme.lightColors.empty())
            for (const auto& [k, v] : theme.lightColors)
                json["light"]["colors"][k] = v;
        if (!theme.darkColors.empty())
            for (const auto& [k, v] : theme.darkColors)
                json["dark"]["colors"][k] = v;
        json["backdrop"] = {{"type", backdropName(theme.backdrop.type)},
                            {"tint", theme.backdrop.tint},
                            {"tintOpacity", theme.backdrop.tintOpacity},
                            {"luminosity", theme.backdrop.luminosity},
                            {"blur", theme.backdrop.blur},
                            {"image", theme.backdrop.image},
                            {"imageFit", theme.backdrop.imageFit},
                            {"imageOpacity", theme.backdrop.imageOpacity}};
        json["shape"]    = {
            {"overlayRadius", theme.shape.overlayRadius},     {"cardRadius", theme.shape.cardRadius},
            {"thumbnailRadius", theme.shape.thumbnailRadius}, {"searchRadius", theme.shape.searchRadius},
            {"borderThickness", theme.shape.borderThickness}, {"shadowDepth", theme.shape.shadowDepth},
            {"spacingScale", theme.shape.spacingScale},       {"focusThickness", theme.shape.focusThickness}};
        json["typography"] = {{"fontFamily", theme.typography.fontFamily},
                              {"title", style(theme.typography.title)},
                              {"appName", style(theme.typography.appName)},
                              {"search", style(theme.typography.search)},
                              {"hint", style(theme.typography.hint)}};
        json["motion"]     = {{"open", animationName(theme.motion.open)},
                              {"close", animationName(theme.motion.close)},
                              {"durationMs", theme.motion.durationMs},
                              {"easing", theme.motion.easing},
                              {"selection", selectionName(theme.motion.selection)},
                              {"hover", hoverName(theme.motion.hover)},
                              {"animateSelection", theme.motion.animateSelection},
                              {"springStiffness", theme.motion.springStiffness}};
        if (theme.background.kind != BackgroundKind::None)
            json["background"] = BackgroundToJson(theme.background);
        json["iconStyle"]    = theme.iconStyle == IconStyle::Monochrome ? "monochrome" : "app";
        json["perAppAccent"] = theme.perAppAccent;
        json["mode"]         = theme.mode;
        return json;
    }

    // ---- Resolve ------------------------------------------------------------------------------

    ResolvedTheme ResolveTheme(const ThemeDocument& theme, bool requestedDark, const SystemColors& system)
    {
        const bool dark = theme.mode == "light" ? false : theme.mode == "dark" ? true : requestedDark;
        ResolvedTheme resolved;
        resolved.name           = theme.name;
        resolved.dark           = dark;
        resolved.highContrast   = system.highContrast;
        resolved.backdrop       = theme.backdrop;
        resolved.shape          = theme.shape;
        resolved.typography     = theme.typography;
        resolved.motion         = theme.motion;
        resolved.perAppAccent   = theme.perAppAccent;
        resolved.iconStyle      = theme.iconStyle;
        resolved.system         = system;
        resolved.backgroundSpec = theme.background;

        Resolver resolver(theme, dark, system, resolved.issues);
        for (auto token : AllColorTokens())
        {
            resolved.colors[std::string(token)] = resolver.Token(token);
        }
        const std::size_t issuesBefore = resolved.issues.size();
        resolved.backdropTint          = resolver.Spec("backdrop.tint", theme.backdrop.tint, "/backdrop/tint");
        if (resolved.issues.size() != issuesBefore)
        {
            resolved.backdropTint = resolved.Get(ColorTokens::OverlayBackground);
        }

        if (system.highContrast)
        {
            ApplyHighContrast(resolved, system);
            return resolved;
        }

        for (const auto& pair : TextPairs())
        {
            if (!pair.checkContrast)
            {
                continue;
            }
            const Color text       = resolved.Get(pair.text);
            const Color background = resolver.BackgroundBehindText(pair.background);
            const double ratio     = ContrastRatio(text, background);
            if (ratio < kContrastAANormalText)
            {
                char message[200];
                std::snprintf(message, sizeof(message),
                              "%s on %s has a contrast of %.1f:1 in %s mode; WCAG AA needs 4.5:1", pair.text.data(),
                              pair.background.data(), ratio, dark ? "dark" : "light");
                resolved.issues.push_back({Severity::Warning, "/colors/" + std::string(pair.text), message});
            }
        }
        return resolved;
    }

    // ---- System colours -----------------------------------------------------------------------

    SystemColors QuerySystemColors()
    {
        SystemColors colors;
        // The accent palette Windows itself uses: 8 RGBA entries, lightest to darkest
        // (light3, light2, light1, accent, dark1, dark2, dark3, unused).
        BYTE palette[32];
        DWORD size = sizeof(palette);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                         L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette, &size) == ERROR_SUCCESS &&
            size >= 28)
        {
            const auto at = [&](int i) { return Color{palette[i * 4], palette[i * 4 + 1], palette[i * 4 + 2], 255}; };
            colors.accentLight = {at(2), at(1), at(0)};
            colors.accent      = at(3);
            colors.accentDark  = {at(4), at(5), at(6)};
        }
        else
        {
            DWORD colorization = 0;
            BOOL opaque        = FALSE;
            if (SUCCEEDED(DwmGetColorizationColor(&colorization, &opaque)))
            {
                colors.accent =
                    Color{static_cast<std::uint8_t>(colorization >> 16), static_cast<std::uint8_t>(colorization >> 8),
                          static_cast<std::uint8_t>(colorization), 255};
            }
        }

        HIGHCONTRASTW highContrast{sizeof(HIGHCONTRASTW)};
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(highContrast), &highContrast, 0))
        {
            colors.highContrast = (highContrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
        }
        const auto sys = [](int index)
        {
            const COLORREF c = GetSysColor(index);
            return Color{GetRValue(c), GetGValue(c), GetBValue(c), 255};
        };
        colors.highContrastColors = {
            {"window", sys(COLOR_WINDOW)},       {"windowText", sys(COLOR_WINDOWTEXT)},
            {"highlight", sys(COLOR_HIGHLIGHT)}, {"highlightText", sys(COLOR_HIGHLIGHTTEXT)},
            {"buttonFace", sys(COLOR_BTNFACE)},  {"buttonText", sys(COLOR_BTNTEXT)},
            {"grayText", sys(COLOR_GRAYTEXT)},   {"hotlight", sys(COLOR_HOTLIGHT)},
        };
        return colors;
    }
}
