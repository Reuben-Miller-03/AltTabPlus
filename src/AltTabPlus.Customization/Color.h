#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace AltTabPlus::Customization
{
    struct Color
    {
        std::uint8_t r = 0;
        std::uint8_t g = 0;
        std::uint8_t b = 0;
        std::uint8_t a = 255;

        bool operator==(const Color&) const = default;
    };

    inline constexpr Color kBlack{0, 0, 0, 255};
    inline constexpr Color kWhite{255, 255, 255, 255};

    // "#RGB", "#RGBA", "#RRGGBB" or "#RRGGBBAA" (case-insensitive).
    std::optional<Color> ParseHexColor(std::string_view text);

    // "#RRGGBB", or "#RRGGBBAA" when not fully opaque.
    std::string ToHex(Color color);

    Color WithAlpha(Color color, std::uint8_t alpha) noexcept;

    // `top` drawn over an opaque `bottom`.
    Color Composite(Color top, Color bottom) noexcept;

    // `top` drawn over `bottom` where both may be translucent ("source over"); the result is
    // translucent too. Use this to layer colours that will themselves be drawn over a backdrop.
    Color Over(Color top, Color bottom) noexcept;

    // WCAG 2.x relative luminance (0 = black, 1 = white) of the opaque colour.
    double RelativeLuminance(Color color) noexcept;

    // WCAG contrast ratio (1–21) of `foreground` on `background`. A translucent foreground is
    // composited onto the background first; the background is treated as opaque.
    double ContrastRatio(Color foreground, Color background) noexcept;

    // WCAG AA thresholds.
    inline constexpr double kContrastAANormalText = 4.5;
    inline constexpr double kContrastAALargeText  = 3.0;

    // Black or white, whichever reads better on `background`.
    Color BestTextColor(Color background) noexcept;
}
