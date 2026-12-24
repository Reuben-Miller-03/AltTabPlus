#include "CardContent.h"

#include <algorithm>
#include <cmath>

namespace AltTabPlus::Customization
{
    namespace
    {
        constexpr double kSmallIcon   = 20;
        constexpr double kButton      = 20;
        constexpr double kHint        = 20;
        constexpr double kBadgeRow    = 18;
        constexpr double kGap         = 6;
        constexpr double kListIcon    = 32;
        constexpr double kLargeIcon   = 64;
        constexpr double kBadgesWidth = 64; // room for about three badges in a list row

        Rect Make(double x, double y, double width, double height)
        {
            return {x, y, std::max(0.0, width), std::max(0.0, height)};
        }

        double IconSize(const LayoutDefinition::Card& card, double fallback)
        {
            return card.iconSize > 0 ? card.iconSize : fallback;
        }
    }

    double LineHeight(const TextStyle& style, double scale) noexcept
    {
        return std::ceil(style.size * 1.35 * scale);
    }

    CardContent ComputeCardContent(const LayoutDefinition& layout, const Typography& typography, double width,
                                   double height, double scale)
    {
        const auto& card = layout.card;
        CardContent content;
        content.scale = scale;

        const double pad      = card.padding * scale;
        const double gap      = kGap * scale;
        const double titleH   = LineHeight(typography.title, scale) * std::max(1, card.titleLines);
        const double appNameH = LineHeight(typography.appName, scale);
        const double innerW   = width - 2 * pad;
        const double innerH   = height - 2 * pad;
        if (innerW <= 0 || innerH <= 0)
        {
            return content;
        }

        const bool hasIcon    = card.Has(CardElement::Icon);
        const bool hasTitle   = card.Has(CardElement::Title);
        const bool hasAppName = card.Has(CardElement::AppName);
        const bool hasPreview = card.Has(CardElement::Preview);
        const bool hasBadges  = card.Has(CardElement::Badges);
        const bool hasClose   = card.Has(CardElement::CloseButton);
        const bool hasHint    = card.Has(CardElement::HintKey);

        if (layout.card.iconPosition == IconPosition::Left)
        {
            // One row: [hint] [icon] [title / app name] [badges] [close]
            double left  = pad;
            double right = width - pad;
            if (hasHint)
            {
                const double size = std::min(kHint * scale, innerH);
                content.hintKey   = Make(left, (height - size) / 2, size, size);
                left += size + gap;
            }
            if (hasIcon)
            {
                const double size = std::min(IconSize(card, kListIcon) * scale, innerH);
                content.icon      = Make(left, (height - size) / 2, size, size);
                left += size + gap;
            }
            if (hasClose)
            {
                const double size   = std::min(kButton * scale, innerH);
                content.closeButton = Make(right - size, (height - size) / 2, size, size);
                right -= size + gap;
            }
            if (hasBadges)
            {
                const double size = std::min(kBadgeRow * scale, innerH);
                const double w    = std::min(kBadgesWidth * scale, std::max(0.0, right - left) / 3);
                content.badges    = Make(right - w, (height - size) / 2, w, size);
                right -= w + gap;
            }
            const double textW = std::max(0.0, right - left);
            // Two lines when the layout's own card height has room (the v2 template decides the
            // same way once, from the layout, so both agree when cards are stretched).
            const double designInnerH = card.height * scale - 2 * pad;
            if (hasTitle && hasAppName && designInnerH >= titleH + appNameH)
            {
                const double top = (height - titleH - appNameH) / 2;
                content.title    = Make(left, top, textW, titleH);
                content.appName  = Make(left, top + titleH, textW, appNameH);
            }
            else if (hasTitle && hasAppName)
            {
                // Too short for two lines: the app name takes a third of the row (after the gap
                // between them), the same as the v2 template TemplateFromV1 makes.
                const double nameW = std::max(0.0, textW - gap) / 3;
                content.title      = Make(left, (height - titleH) / 2, textW - nameW - gap, titleH);
                content.appName    = Make(right - nameW, (height - appNameH) / 2, nameW, appNameH);
            }
            else if (hasTitle)
            {
                content.title = Make(left, (height - titleH) / 2, textW, titleH);
            }
            else if (hasAppName)
            {
                content.appName = Make(left, (height - appNameH) / 2, textW, appNameH);
            }
            return content;
        }

        if (hasPreview)
        {
            // Header row: icon, title, close button.
            const double headerH = std::max({hasIcon ? IconSize(card, kSmallIcon) * scale : 0.0,
                                             hasTitle ? titleH : 0.0, hasClose ? kButton * scale : 0.0});
            double left          = pad;
            double right         = width - pad;
            if (hasIcon)
            {
                const double size = IconSize(card, kSmallIcon) * scale;
                content.icon      = Make(left, pad + (headerH - size) / 2, size, size);
                left += size + gap;
            }
            if (hasClose)
            {
                const double size   = kButton * scale;
                content.closeButton = Make(right - size, pad + (headerH - size) / 2, size, size);
                right -= size + gap;
            }
            if (hasTitle)
            {
                content.title = Make(left, pad + (headerH - titleH) / 2, right - left, titleH);
            }
            double top = pad + (headerH > 0 ? headerH + gap : 0);
            if (hasAppName)
            {
                content.appName = Make(pad, top, innerW, appNameH);
                top += appNameH + gap;
            }
            const Rect preview = Make(pad, top, innerW, height - pad - top);
            content.preview    = preview;
            if (hasHint)
            {
                const double size = std::min(kHint * scale, preview.height);
                content.hintKey   = Make(preview.x + gap, preview.y + gap, size, size);
            }
            if (hasBadges)
            {
                const double size = std::min(kBadgeRow * scale, preview.height);
                content.badges    = Make(preview.x + gap, preview.Bottom() - gap - size, preview.width - 2 * gap, size);
            }
            return content;
        }

        // Icon on top, no preview: a large centred icon, text underneath.
        const double textH = (hasTitle ? titleH : 0.0) + (hasAppName ? appNameH : 0.0);
        double bottom      = height - pad;
        if (hasAppName)
        {
            content.appName = Make(pad, bottom - appNameH, innerW, appNameH);
            bottom -= appNameH;
        }
        if (hasTitle)
        {
            content.title = Make(pad, bottom - titleH, innerW, titleH);
            bottom -= titleH;
        }
        if (hasIcon)
        {
            const double available = innerH - textH - (textH > 0 ? gap : 0);
            const double size      = std::max(0.0, std::min({IconSize(card, kLargeIcon) * scale, innerW, available}));
            content.icon           = Make((width - size) / 2, pad + (available - size) / 2, size, size);
        }
        if (hasHint)
        {
            const double size = std::min(kHint * scale, innerH);
            content.hintKey   = Make(pad, pad, size, size);
        }
        if (hasClose)
        {
            const double size   = std::min(kButton * scale, innerH);
            content.closeButton = Make(width - pad - size, pad, size, size);
        }
        if (hasBadges)
        {
            const double size = std::min(kBadgeRow * scale, innerH);
            content.badges    = Make(pad, pad + (hasHint ? kHint * scale + gap : 0), innerW, size);
        }
        return content;
    }
}
