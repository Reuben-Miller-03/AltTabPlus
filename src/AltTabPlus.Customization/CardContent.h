#pragma once

#include <optional>

#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Theme.h"

namespace AltTabPlus::Customization
{
    // Where each part of one card goes, relative to the card's top-left, in DIPs.
    // Parts the layout doesn't show are empty. The UI places
    // elements exactly here, so all card geometry stays in tested C++.
    struct CardContent
    {
        std::optional<Rect> icon;
        std::optional<Rect> title;
        std::optional<Rect> appName;
        std::optional<Rect> preview; // window preview
        std::optional<Rect> badges;  // a row of small badges (pinned, admin, …), filled from the left
        std::optional<Rect> closeButton;
        std::optional<Rect> hintKey;
        double scale = 1.0; // multiply font sizes by this (cards shrunk to fit)
    };

    // Lays out one card of `width` x `height` DIPs. `scale` is LayoutGeometry::scale, so padding,
    // icons and text shrink along with the cards.
    //  - Icon on top with a preview: a header row (icon, title, close button), then the app
    //    name, then the preview filling the rest, with badges and the hint key over it.
    //  - Icon on top without a preview: a large centred icon with the title (and app name) below.
    //  - Icon on the left (list rows): [hint] [icon] [title / app name] [badges] [close].
    CardContent ComputeCardContent(const LayoutDefinition& layout, const Typography& typography, double width,
                                   double height, double scale = 1.0);

    // Height of one line of text in a style, in DIPs.
    double LineHeight(const TextStyle& style, double scale = 1.0) noexcept;
}
