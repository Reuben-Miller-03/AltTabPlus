#include "pch.h"

#include "SwitcherPreview.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/Appearance.h"
#include "AltTabPlus.Engine/OverlayModel.h"
#include "AltTabPlus.Engine/SampleData.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;

namespace AltTabPlus::UI
{
    namespace
    {
        Media::SolidColorBrush Brush(const Customization::Color& color)
        {
            return Media::SolidColorBrush(Windows::UI::Color{color.a, color.r, color.g, color.b});
        }

        TextBlock Text(const std::wstring& text, const Customization::TextStyle& style, double scale,
                       const Customization::Color& color, const std::wstring& font)
        {
            TextBlock block;
            block.Text(text);
            block.FontSize(std::max(6.0, style.size * scale));
            block.FontWeight(Windows::UI::Text::FontWeight{static_cast<uint16_t>(style.weight)});
            if (!font.empty())
                block.FontFamily(Media::FontFamily(font));
            block.Foreground(Brush(color));
            block.TextTrimming(TextTrimming::CharacterEllipsis);
            block.TextWrapping(TextWrapping::NoWrap);
            // A picture of text, not text for Narrator to read out.
            Automation::AutomationProperties::SetAccessibilityView(block, Automation::Peers::AccessibilityView::Raw);
            return block;
        }

        void Place(Canvas& canvas, const FrameworkElement& element, const Customization::Rect& rect, double dx,
                   double dy)
        {
            element.Width(std::max(0.0, rect.width));
            element.Height(std::max(0.0, rect.height));
            Canvas::SetLeft(element, rect.x + dx);
            Canvas::SetTop(element, rect.y + dy);
            canvas.Children().Append(element);
        }
    }

    namespace
    {
        FrameworkElement Draw(const Customization::LayoutDefinition& layout, const Customization::ResolvedTheme& theme,
                              double maxWidth, std::size_t windows, RECT workArea)
        {
            Engine::StateSnapshot snapshot;
            snapshot.state   = Engine::SwitcherState::Visible;
            snapshot.entries = Engine::SampleEntries(Engine::SampleSet::Typical);
            if (windows > 0 && snapshot.entries.size() > windows)
                snapshot.entries.resize(windows);
            snapshot.selected = 1;
            snapshot.layout   = std::make_shared<const Customization::LayoutDefinition>(layout);
            snapshot.theme    = std::make_shared<const Customization::ResolvedTheme>(theme);
            auto input        = Engine::MakeGeometryInput(snapshot.entries, snapshot.selected, workArea, 96, POINT{},
                                                          layout.search.mode == Customization::SearchMode::Always);
            input.typography  = &theme.typography;
            snapshot.geometry =
                std::make_shared<const Customization::LayoutGeometry>(Customization::ComputeLayout(layout, input));
            const Engine::OverlayView view = Engine::BuildOverlayView(snapshot, nullptr);

            Canvas canvas;
            if (!view.visible)
                return canvas;
            const auto& shape = theme.shape;
            const auto font   = Common::ToUtf16(theme.typography.fontFamily);
            canvas.Width(view.overlay.width);
            canvas.Height(view.overlay.height);

            // The overlay: its backdrop tint under its own background, then its border.
            Border overlay;
            auto tint = theme.backdropTint;
            tint.a    = 255;
            if (Customization::IsInvisible(theme.backdrop))
                overlay.Background(nullptr);
            else if (theme.backdrop.type == Customization::BackdropType::Transparent)
                overlay.Background(Brush(Customization::WithAlpha(
                    tint, static_cast<std::uint8_t>(std::lround(255 * std::min(theme.backdrop.tintOpacity, 1.0))))));
            else
                overlay.Background(
                    Brush(Customization::Composite(theme.Get(Customization::ColorTokens::OverlayBackground), tint)));
            overlay.BorderBrush(Brush(theme.Get(Customization::ColorTokens::OverlayBorder)));
            overlay.BorderThickness(
                Thickness{shape.borderThickness, shape.borderThickness, shape.borderThickness, shape.borderThickness});
            overlay.CornerRadius(
                CornerRadius{shape.overlayRadius, shape.overlayRadius, shape.overlayRadius, shape.overlayRadius});
            Place(canvas, overlay, {0, 0, view.overlay.width, view.overlay.height}, 0, 0);

            if (view.searchBar)
            {
                Border search;
                search.Background(Brush(theme.Get(Customization::ColorTokens::SearchBackground)));
                search.CornerRadius(
                    CornerRadius{shape.searchRadius, shape.searchRadius, shape.searchRadius, shape.searchRadius});
                search.Padding(Thickness{10, 0, 10, 0});
                auto placeholder = Text(view.searchPlaceholder, theme.typography.search, 1.0,
                                        theme.Get(Customization::ColorTokens::SearchPlaceholder), font);
                placeholder.VerticalAlignment(VerticalAlignment::Center);
                search.Child(placeholder);
                Place(canvas, search, *view.searchBar, 0, 0);
            }

            const double dx = view.content.x;
            const double dy = view.content.y;
            for (const auto& header : view.headers)
            {
                auto label = Text(header.label, theme.typography.appName, 1.0,
                                  theme.Get(Customization::ColorTokens::TextSecondary), font);
                Place(canvas, label, header.rect, dx, dy);
            }
            // A carousel's cards overlap (the furthest first), and may show twice.
            struct Drawn
            {
                const Engine::CardView* card;
                Customization::Rect rect;
                double tilt = 0;
                int z       = 0;
            };
            std::vector<Drawn> order;
            const std::size_t pieces = view.carousel ? static_cast<std::size_t>(view.path.Pieces()) : view.cards.size();
            for (std::size_t i = 0; i < pieces && !view.cards.empty(); ++i)
            {
                const auto& card = view.cards[i % view.cards.size()];
                if (!view.carousel)
                {
                    order.push_back({&card, card.rect});
                    continue;
                }
                const auto pose = view.path.At(static_cast<double>(i) - view.selected);
                if (pose.opacity > 0)
                    order.push_back({&card, pose.rect, pose.tilt, pose.z});
            }
            std::stable_sort(order.begin(), order.end(), [](const Drawn& a, const Drawn& b) { return a.z < b.z; });
            const auto opaque =
                Customization::Composite(theme.Get(Customization::ColorTokens::OverlayBackground), tint);
            Canvas whole = canvas;
            for (const auto& item : order)
            {
                const auto& card = *item.card;
                if (item.rect.y + item.rect.height > view.content.height + 1)
                    continue; // below the fold: the overlay would scroll
                Canvas target = whole;
                double x0 = view.content.x, y0 = view.content.y;
                Customization::Rect place = item.rect;
                if (view.carousel)
                {
                    // Drawn at the front card's size, then turned and scaled as one, as the overlay does.
                    Canvas turned;
                    if (item.tilt != 0)
                    {
                        Media::PlaneProjection projection;
                        projection.RotationY(item.tilt);
                        turned.Projection(projection);
                    }
                    Canvas mount;
                    Media::CompositeTransform scale;
                    scale.ScaleX(item.rect.width / view.front.width);
                    scale.ScaleY(item.rect.height / view.front.height);
                    mount.RenderTransform(scale);
                    Place(mount, turned, view.front, 0, 0);
                    Place(whole, mount, item.rect, x0, y0);
                    target = turned;
                    x0 = y0 = 0;
                    place   = view.front;
                }
                Border box;
                auto background = theme.Get(card.selected ? Customization::ColorTokens::CardSelected
                                                          : Customization::ColorTokens::CardBackground);
                if (view.carousel)
                    background = Customization::Composite(background, opaque);
                box.Background(Brush(background));
                const double outline = card.selected ? std::max(2.0, shape.borderThickness) : shape.borderThickness;
                box.BorderBrush(Brush(theme.Get(card.selected ? Customization::ColorTokens::SelectedOutline
                                                              : Customization::ColorTokens::CardBorder)));
                box.BorderThickness(Thickness{outline, outline, outline, outline});
                box.CornerRadius(CornerRadius{shape.cardRadius, shape.cardRadius, shape.cardRadius, shape.cardRadius});
                Place(target, box, place, x0, y0);

                const double x      = place.x + x0;
                const double y      = place.y + y0;
                const auto& content = card.content;
                if (content.preview)
                {
                    Border preview;
                    auto fill = theme.Get(Customization::ColorTokens::TextSecondary);
                    fill.a    = 40;
                    preview.Background(Brush(fill));
                    preview.CornerRadius(CornerRadius{shape.thumbnailRadius, shape.thumbnailRadius,
                                                      shape.thumbnailRadius, shape.thumbnailRadius});
                    Place(target, preview, *content.preview, x, y);
                }
                if (content.icon)
                {
                    Border icon;
                    auto fill = theme.Get(Customization::ColorTokens::SelectedOutline);
                    fill.a    = 200;
                    icon.Background(Brush(fill));
                    icon.CornerRadius(CornerRadius{4, 4, 4, 4});
                    Place(target, icon, *content.icon, x, y);
                }
                if (content.title)
                {
                    auto title = Text(card.title, theme.typography.title, content.scale,
                                      theme.Get(Customization::ColorTokens::TextPrimary), font);
                    Place(target, title, *content.title, x, y);
                }
                if (content.appName)
                {
                    auto app = Text(card.appName, theme.typography.appName, content.scale,
                                    theme.Get(Customization::ColorTokens::TextSecondary), font);
                    Place(target, app, *content.appName, x, y);
                }
            }

            Viewbox fit;
            fit.Child(canvas);
            fit.Stretch(Media::Stretch::Uniform);
            fit.StretchDirection(StretchDirection::DownOnly);
            fit.MaxWidth(maxWidth);
            fit.MaxHeight(maxWidth * 0.6);
            fit.HorizontalAlignment(HorizontalAlignment::Left);
            Automation::AutomationProperties::SetName(
                fit, Common::Localization::Tr("preview.name", L"Preview of the switcher with this look"));
            return fit;
        }
        // A common laptop or desktop screen's work area at 100 %, and a small one.
        constexpr RECT kScreen{0, 0, 1920, 1040};
        constexpr RECT kSmallScreen{0, 0, 960, 700};
    }

    FrameworkElement SwitcherPreview(const Customization::LayoutDefinition& layout,
                                     const Customization::ResolvedTheme& theme, double maxWidth)
    {
        return Draw(layout, theme, maxWidth, 0, kScreen);
    }

    FrameworkElement LookPreview(const Look& look, double maxWidth)
    {
        const Customization::Catalog catalog(Engine::AppDataFolder());
        const bool dark = look.colorMode == "system" ? Engine::AppsUseDarkMode() : look.colorMode == "dark";
        auto theme =
            Customization::ResolveTheme(catalog.LoadTheme(look.theme), dark, Customization::QuerySystemColors());
        auto layout = catalog.LoadLayout(look.layout);
        Customization::ScaleTypography(theme.typography, std::clamp(look.textScale, 0.8, 2.0));
        Customization::ApplyCardScale(layout, look.cardScale);
        Customization::ApplySpacingScale(layout, theme.shape.spacingScale);
        return Draw(layout, theme, maxWidth, look.windows, look.smallScreen ? kSmallScreen : kScreen);
    }
}
