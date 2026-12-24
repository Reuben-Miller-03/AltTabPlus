#include "pch.h"

#include "CardEffects.h"

#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.Foundation.Numerics.h>

#include "BackgroundLayer.h"

namespace Customization = ::AltTabPlus::Customization;
namespace Tokens        = Customization::ColorTokens;
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;

namespace winrt::AltTabPlus_UI
{
    namespace
    {
        Windows::UI::Color ToUi(Customization::Color c)
        {
            return Windows::UI::Color{c.a, c.r, c.g, c.b};
        }

        Image NineGrid(ImageSource const& source, const Customization::ShadowImage& shadow)
        {
            Image image;
            image.Source(source);
            image.Stretch(Stretch::Fill);
            image.NineGrid(Thickness{shadow.gridLeft, shadow.gridTop, shadow.gridRight, shadow.gridBottom});
            image.IsHitTestVisible(false);
            return image;
        }

        void PlaceAround(FrameworkElement const& element, const Customization::ShadowImage& shadow,
                         const Customization::Rect& rect)
        {
            Canvas::SetLeft(element, rect.x - shadow.left);
            Canvas::SetTop(element, rect.y - shadow.top);
            element.Width(rect.width + shadow.left + shadow.right);
            element.Height(rect.height + shadow.top + shadow.bottom);
        }

        CompositeTransform TransformOf(UIElement const& element)
        {
            auto transform = element.RenderTransform().try_as<CompositeTransform>();
            if (!transform)
            {
                transform = CompositeTransform();
                element.RenderTransform(transform);
            }
            return transform;
        }
    }

    void CardEffects::SetTheme(const Customization::ResolvedTheme& theme, bool reducedMotion)
    {
        m_reducedMotion = reducedMotion;
        m_selection     = theme.highContrast ? Customization::SelectionEffect::None : theme.motion.selection;
        m_hover         = theme.motion.hover;
        m_animate       = theme.motion.animateSelection;
        m_spring        = Customization::SelectionSpring(theme.motion.springStiffness);
        m_durationMs    = std::clamp(theme.motion.durationMs, 60, 400);
        m_cardRadius    = theme.shape.cardRadius;
        m_outline       = std::max(2.0, theme.shape.borderThickness);
        m_outlineColor  = ToUi(theme.Get(Tokens::SelectedOutline));

        m_shadowSource   = nullptr;
        const auto shape = Customization::CardShadow(theme.shape.shadowDepth);
        const auto color = theme.Get(Tokens::Shadow);
        if (shape.Visible() && color.a > 0 && !theme.highContrast)
        {
            m_shadow       = Customization::MakeShadow(m_cardRadius, shape.blur, shape.offsetY, color);
            m_shadowSource = ToImageSource(m_shadow.bitmap);
        }
        m_glowSource = nullptr;
        if (m_selection == Customization::SelectionEffect::Glow)
        {
            const auto glowColor = theme.Get(Tokens::SelectedOutline);
            const auto glow      = Customization::SelectionGlow(theme.shape.shadowDepth);
            m_glow               = Customization::MakeShadow(m_cardRadius, glow.blur, 0, glowColor);
            m_glowSource         = ToImageSource(m_glow.bitmap);
        }
    }

    void CardEffects::Begin(Canvas const& cards, std::size_t cardCount)
    {
        m_cards       = cards;
        m_shadows     = m_shadowSource && cardCount <= Customization::kMaxShadowedCards;
        m_shadowIndex = 0;
        m_ring        = nullptr;
        m_glowImage   = nullptr;
        if (m_glowSource)
        {
            m_glowImage = NineGrid(m_glowSource, m_glow);
            m_glowImage.Visibility(Visibility::Collapsed);
            m_cards.Children().Append(m_glowImage); // shadows go in front of it, cards after it
        }
    }

    Image CardEffects::AddShadow(const Customization::Rect& rect, double)
    {
        if (!m_cards)
            return nullptr;
        auto image = MakeShadowFor(rect);
        if (image)
            m_cards.Children().InsertAt(static_cast<uint32_t>(m_shadowIndex++), image);
        return image;
    }

    Image CardEffects::MakeShadowFor(const Customization::Rect& rect)
    {
        if (!m_shadows)
            return nullptr;
        auto image = NineGrid(m_shadowSource, m_shadow);
        PlaceAround(image, m_shadow, rect);
        return image;
    }

    void CardEffects::Place(Image const& shadow, const Customization::Rect& rect)
    {
        if (shadow)
            PlaceAround(shadow, m_shadow, rect);
    }

    void CardEffects::Select(const std::optional<Customization::Rect>& rect,
                             const std::optional<Customization::Rect>& from, double scale)
    {
        if (!m_cards)
            return;
        if (m_glowImage)
        {
            m_glowImage.Visibility(rect ? Visibility::Visible : Visibility::Collapsed);
            if (rect)
                PlaceAround(m_glowImage, m_glow, *rect);
        }
        if (m_selection != Customization::SelectionEffect::Slide)
            return;
        if (!m_ring)
        {
            m_ring = Border();
            m_ring.IsHitTestVisible(false);
            m_ring.BorderBrush(SolidColorBrush(m_outlineColor));
            m_cards.Children().Append(m_ring);
        }
        m_ring.Visibility(rect ? Visibility::Visible : Visibility::Collapsed);
        if (!rect)
            return;
        const double r = m_cardRadius * scale;
        m_ring.CornerRadius(CornerRadius{r, r, r, r});
        m_ring.BorderThickness(Thickness{m_outline, m_outline, m_outline, m_outline});
        Canvas::SetLeft(m_ring, rect->x);
        Canvas::SetTop(m_ring, rect->y);
        m_ring.Width(rect->width);
        m_ring.Height(rect->height);
        if (!from || !Animate() || (from->x == rect->x && from->y == rect->y))
            return;
        // Already at the new card; glide in from the old one.
        auto visual = Hosting::ElementCompositionPreview::GetElementVisual(m_ring);
        Hosting::ElementCompositionPreview::SetIsTranslationEnabled(m_ring, true);
        auto spring = visual.Compositor().CreateSpringVector3Animation();
        using Windows::Foundation::Numerics::float3;
        spring.InitialValue(Windows::Foundation::IReference<float3>(
            float3{static_cast<float>(from->x - rect->x), static_cast<float>(from->y - rect->y), 0.0f}));
        spring.FinalValue(float3{0.0f, 0.0f, 0.0f});
        spring.Period(std::chrono::duration_cast<Windows::Foundation::TimeSpan>(
            std::chrono::duration<double, std::milli>(m_spring.periodMs)));
        spring.DampingRatio(static_cast<float>(m_spring.damping));
        visual.StartAnimation(L"Translation", spring);
    }

    void CardEffects::Front(const Customization::Rect& rect, double strength, int zIndex)
    {
        if (!m_glowImage)
            return;
        m_glowImage.Visibility(strength > 0 ? Visibility::Visible : Visibility::Collapsed);
        m_glowImage.Opacity(strength);
        PlaceAround(m_glowImage, m_glow, rect);
        Canvas::SetZIndex(m_glowImage, zIndex);
    }

    void CardEffects::Transform(Border const& card, Image const& shadow, bool selected, bool hovered)
    {
        const bool grow = m_selection == Customization::SelectionEffect::Grow;
        const bool lift = m_hover == Customization::HoverEffect::Lift;
        if (!grow && !lift)
            return;
        // "Grow" shrinks the other cards instead of enlarging the selected one, so the selected
        // card never pokes out of the scroll area (which clips) and keeps its real size.
        const double scale = grow && !selected ? 1.0 / Customization::kGrowScale : 1.0;
        const double dy    = lift && hovered ? -Customization::kLiftDips : 0.0;
        const auto apply   = [&](UIElement const& element, double centerX, double centerY)
        {
            auto transform = TransformOf(element);
            transform.CenterX(centerX);
            transform.CenterY(centerY);
            if (transform.ScaleX() == scale && transform.TranslateY() == dy)
                return;
            if (!Animate())
            {
                transform.ScaleX(scale);
                transform.ScaleY(scale);
                transform.TranslateY(dy);
                return;
            }
            Animation::Storyboard story;
            Animation::CubicEase ease;
            ease.EasingMode(Animation::EasingMode::EaseOut);
            const auto add = [&](const wchar_t* property, double to)
            {
                Animation::DoubleAnimation animation;
                animation.To(to);
                animation.Duration(DurationHelper::FromTimeSpan(std::chrono::milliseconds(m_durationMs)));
                animation.EasingFunction(ease);
                Animation::Storyboard::SetTarget(animation, transform);
                Animation::Storyboard::SetTargetProperty(animation, property);
                story.Children().Append(animation);
            };
            add(L"ScaleX", scale);
            add(L"ScaleY", scale);
            add(L"TranslateY", dy);
            story.Begin();
        };
        apply(card, card.Width() / 2, card.Height() / 2);
        if (shadow)
            apply(shadow, m_shadow.left + card.Width() / 2, m_shadow.top + card.Height() / 2);
    }
}
