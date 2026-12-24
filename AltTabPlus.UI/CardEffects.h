#pragma once

#include "AltTabPlus.Customization/Effects.h"
#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Theme.h"

namespace winrt::AltTabPlus_UI
{
    // The theme's card shadows and selection/hover effects, for one
    // canvas of cards. Shadows and the glow are small nine-grid pictures from
    // Customization::MakeShadow (no composition effects, so snapshots show them and they cost one
    // image each); "slide" is one outline moved with a composition spring; "grow" and "lift" are
    // render transforms. Everything is placed at its final spot first and animated from where it
    // was, so a still frame is always right. UI thread only.
    class CardEffects
    {
    public:
        void SetTheme(const ::AltTabPlus::Customization::ResolvedTheme& theme, bool reducedMotion);
        void SetReducedMotion(bool reduced) noexcept { m_reducedMotion = reduced; }

        // A new set of cards on `cards`: their shadows (when the theme has them and there are at
        // most kMaxShadowedCards) go under every card, the glow and slide outline with them.
        void Begin(Microsoft::UI::Xaml::Controls::Canvas const& cards, std::size_t cardCount);
        // The shadow for a card (null when there's none), already in the canvas under the cards.
        Microsoft::UI::Xaml::Controls::Image AddShadow(const ::AltTabPlus::Customization::Rect& rect, double scale);
        // A carousel card's shadow, for the card at the origin of a canvas of its own: it moves,
        // turns and fades with the card. Not in any canvas yet; null when there's none.
        Microsoft::UI::Xaml::Controls::Image MakeShadowFor(const ::AltTabPlus::Customization::Rect& rect);
        void Place(Microsoft::UI::Xaml::Controls::Image const& shadow, const ::AltTabPlus::Customization::Rect& rect);

        // The selection moved to `rect` (or away: nullopt). `from` is where it was, for the slide.
        void Select(const std::optional<::AltTabPlus::Customization::Rect>& rect,
                    const std::optional<::AltTabPlus::Customization::Rect>& from, double scale);
        // Carousel layouts: the glow round the front place, as strong as a card is in it. (Their
        // cards draw their own outline.)
        void Front(const ::AltTabPlus::Customization::Rect& rect, double strength, int zIndex);
        // A card's grow (selected) and lift (hovered), for it and its shadow.
        void Transform(Microsoft::UI::Xaml::Controls::Border const& card,
                       Microsoft::UI::Xaml::Controls::Image const& shadow, bool selected, bool hovered);

        // The selected card draws its own outline unless the slide does it.
        bool CardDrawsOutline() const noexcept
        {
            return m_selection != ::AltTabPlus::Customization::SelectionEffect::Slide;
        }
        bool HoverTints() const noexcept { return m_hover == ::AltTabPlus::Customization::HoverEffect::Tint; }

    private:
        bool Animate() const noexcept { return m_animate && !m_reducedMotion; }

        Microsoft::UI::Xaml::Controls::Canvas m_cards{nullptr};
        Microsoft::UI::Xaml::Media::ImageSource m_shadowSource{nullptr};
        Microsoft::UI::Xaml::Media::ImageSource m_glowSource{nullptr};
        ::AltTabPlus::Customization::ShadowImage m_shadow; // geometry of the source pictures
        ::AltTabPlus::Customization::ShadowImage m_glow;
        bool m_shadows = false; // this set of cards gets shadows
        Microsoft::UI::Xaml::Controls::Image m_glowImage{nullptr};
        Microsoft::UI::Xaml::Controls::Border m_ring{nullptr};
        std::size_t m_shadowIndex = 0; // where the next shadow goes (under the cards)

        ::AltTabPlus::Customization::SelectionEffect m_selection = ::AltTabPlus::Customization::SelectionEffect::None;
        ::AltTabPlus::Customization::HoverEffect m_hover         = ::AltTabPlus::Customization::HoverEffect::Tint;
        ::AltTabPlus::Customization::Spring m_spring;
        double m_cardRadius  = 6;
        double m_outline     = 2;
        int m_durationMs     = 150;
        bool m_animate       = true;
        bool m_reducedMotion = false;
        Windows::UI::Color m_outlineColor{};
    };
}
