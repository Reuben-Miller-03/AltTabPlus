#include "Color.h"

#include <cmath>
#include <cstdio>

namespace AltTabPlus::Customization
{
    namespace
    {
        int HexDigit(char c) noexcept
        {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return c - 'a' + 10;
            if (c >= 'A' && c <= 'F')
                return c - 'A' + 10;
            return -1;
        }

        double Linear(std::uint8_t channel) noexcept
        {
            const double c = channel / 255.0;
            return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        }
    }

    std::optional<Color> ParseHexColor(std::string_view text)
    {
        if (text.empty() || text[0] != '#')
        {
            return std::nullopt;
        }
        text.remove_prefix(1);
        int digits[8];
        if (text.size() != 3 && text.size() != 4 && text.size() != 6 && text.size() != 8)
        {
            return std::nullopt;
        }
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            digits[i] = HexDigit(text[i]);
            if (digits[i] < 0)
            {
                return std::nullopt;
            }
        }
        const auto pair   = [&](std::size_t i) { return static_cast<std::uint8_t>(digits[i] * 16 + digits[i + 1]); };
        const auto single = [&](std::size_t i) { return static_cast<std::uint8_t>(digits[i] * 17); };
        switch (text.size())
        {
        case 3:  return Color{single(0), single(1), single(2), 255};
        case 4:  return Color{single(0), single(1), single(2), single(3)};
        case 6:  return Color{pair(0), pair(2), pair(4), 255};
        default: return Color{pair(0), pair(2), pair(4), pair(6)};
        }
    }

    std::string ToHex(Color color)
    {
        char buffer[10];
        if (color.a == 255)
        {
            std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", color.r, color.g, color.b);
        }
        else
        {
            std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X%02X", color.r, color.g, color.b, color.a);
        }
        return buffer;
    }

    Color WithAlpha(Color color, std::uint8_t alpha) noexcept
    {
        color.a = alpha;
        return color;
    }

    Color Composite(Color top, Color bottom) noexcept
    {
        const double a   = top.a / 255.0;
        const auto blend = [a](std::uint8_t t, std::uint8_t b)
        { return static_cast<std::uint8_t>(std::lround(t * a + b * (1.0 - a))); };
        return Color{blend(top.r, bottom.r), blend(top.g, bottom.g), blend(top.b, bottom.b), 255};
    }

    Color Over(Color top, Color bottom) noexcept
    {
        const double at  = top.a / 255.0;
        const double ab  = bottom.a / 255.0;
        const double out = at + ab * (1.0 - at);
        if (out <= 0.0)
        {
            return Color{0, 0, 0, 0};
        }
        const auto blend = [&](std::uint8_t t, std::uint8_t b)
        { return static_cast<std::uint8_t>(std::lround((t * at + b * ab * (1.0 - at)) / out)); };
        return Color{blend(top.r, bottom.r), blend(top.g, bottom.g), blend(top.b, bottom.b),
                     static_cast<std::uint8_t>(std::lround(out * 255.0))};
    }

    double RelativeLuminance(Color color) noexcept
    {
        return 0.2126 * Linear(color.r) + 0.7152 * Linear(color.g) + 0.0722 * Linear(color.b);
    }

    double ContrastRatio(Color foreground, Color background) noexcept
    {
        const Color opaqueBackground = WithAlpha(background, 255);
        const Color shown            = foreground.a == 255 ? foreground : Composite(foreground, opaqueBackground);
        const double l1              = RelativeLuminance(shown);
        const double l2              = RelativeLuminance(opaqueBackground);
        const double lighter = l1 > l2 ? l1 : l2, darker = l1 > l2 ? l2 : l1;
        return (lighter + 0.05) / (darker + 0.05);
    }

    Color BestTextColor(Color background) noexcept
    {
        return ContrastRatio(kBlack, background) >= ContrastRatio(kWhite, background) ? kBlack : kWhite;
    }
}
