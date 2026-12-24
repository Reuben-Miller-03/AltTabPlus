#pragma once

#include <string>

#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Theme.h"

namespace AltTabPlus::UI
{
    // A small rendered switcher for the theme and layout editors:
    // sample windows laid out by the layout's geometry and painted with the theme's
    // colours, corners and fonts, from the same Engine::BuildOverlayView data the overlay draws.
    // Live thumbnails become icon placeholders, and the backdrop is its tint. Fits `maxWidth`.
    winrt::Microsoft::UI::Xaml::FrameworkElement SwitcherPreview(const Customization::LayoutDefinition& layout,
                                                                 const Customization::ResolvedTheme& theme,
                                                                 double maxWidth);

    // A look by name, as the switcher would show it: the theme in `colorMode` (the setting's
    // "system", "light" or "dark"), text and cards at their sizes. Names that are gone fall back
    // as the engine's do.
    struct Look
    {
        std::string theme;
        std::string layout;
        std::string colorMode = "system";
        double textScale      = 1;
        double cardScale      = 1;
        // For a small picture: fewer windows, on a smaller screen, so what it shows can be made out.
        std::size_t windows = 0; // 0: all the samples
        bool smallScreen    = false;
    };
    winrt::Microsoft::UI::Xaml::FrameworkElement LookPreview(const Look& look, double maxWidth);
}
