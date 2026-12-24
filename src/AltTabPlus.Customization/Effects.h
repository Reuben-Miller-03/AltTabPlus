#pragma once

#include <cstddef>

#include "Background.h"
#include "Color.h"

namespace AltTabPlus::Customization
{
    // Card shadows, the selection glow and the selection spring
    // ("Hover and selection effects"). Pure maths; the overlay draws the results.

    // A soft shadow of a rounded rectangle as a small nine-grid picture (1 pixel = 1 DIP). The
    // card's own area is cut out, so the shadow never shows through translucent cards. Draw it at
    // the card's rectangle grown by `left/top/right/bottom`, stretched with the `grid*` insets.
    struct ShadowImage
    {
        Bitmap bitmap;
        double left = 0, top = 0, right = 0, bottom = 0;                 // how far it reaches past the card
        double gridLeft = 0, gridTop = 0, gridRight = 0, gridBottom = 0; // nine-grid insets in pixels
    };
    ShadowImage MakeShadow(double cornerRadius, double blur, double offsetY, Color color);

    // shape.shadowDepth as a shadow: blur depth/2, dropped depth/8.
    struct ShadowShape
    {
        double blur    = 0;
        double offsetY = 0;
        bool Visible() const noexcept { return blur >= 0.5; }
    };
    ShadowShape CardShadow(double shadowDepth) noexcept;
    // The selection "glow": a halo that doesn't drop.
    ShadowShape SelectionGlow(double shadowDepth) noexcept;

    // Card shadows stay within the first-frame budget only up to this many cards.
    inline constexpr std::size_t kMaxShadowedCards = 60;

    inline constexpr double kGrowScale = 1.04; // motion.selection "grow"
    inline constexpr double kLiftDips  = 3;    // motion.hover "lift"

    // The spring for motion.selection "slide": springStiffness (unit mass) as a period, with a
    // little overshoot.
    struct Spring
    {
        double periodMs = 0;
        double damping  = 0.8;
    };
    Spring SelectionSpring(double stiffness) noexcept;

    // A carousel's glide: a position that follows a target with a critically damped spring. It
    // never overshoots, and a new target on the way bends the movement instead of restarting it,
    // so quick key presses make one smooth run.
    class Glide
    {
    public:
        // About how long one step takes to settle, from motion.durationMs.
        static double SettleMs(int durationMs) noexcept;

        void Jump(double position) noexcept;
        // Only bends the movement. The further behind, the faster: a held key is never outrun.
        void MoveTo(double target) noexcept;
        // Returns false once it has arrived (and Position() is the target exactly).
        bool Step(double elapsedMs, double settleMs) noexcept;
        double Position() const noexcept { return m_position; }
        double Target() const noexcept { return m_target; }
        bool Moving() const noexcept { return m_position != m_target; }

    private:
        double m_position = 0;
        double m_target   = 0;
        double m_velocity = 0; // places per ms
    };
}
