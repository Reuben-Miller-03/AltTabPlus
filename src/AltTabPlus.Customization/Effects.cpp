#include "Effects.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace AltTabPlus::Customization
{
    namespace
    {
        // How much of the pixel at (px, py) a rounded rectangle covers (0–1), antialiased by
        // distance.
        double Coverage(double px, double py, double x, double y, double w, double h, double r)
        {
            const double cx       = std::clamp(px, x + r, x + w - r);
            const double cy       = std::clamp(py, y + r, y + h - r);
            const double dx       = px - cx;
            const double dy       = py - cy;
            const double distance = std::sqrt(dx * dx + dy * dy) - r; // < 0 inside
            return std::clamp(0.5 - distance, 0.0, 1.0);
        }
    }

    ShadowImage MakeShadow(double cornerRadius, double blur, double offsetY, Color color)
    {
        ShadowImage out;
        const int e   = static_cast<int>(std::ceil(std::max(0.0, blur) * 1.5)) + 1; // reach of the blur
        const int r   = static_cast<int>(std::ceil(std::clamp(cornerRadius, 0.0, 64.0)));
        const int off = static_cast<int>(std::ceil(std::clamp(offsetY, 0.0, 32.0)));
        // A card just big enough for its corners plus a stretchable middle of 2 pixels.
        const int coreW = 2 * r + 4;
        const int coreH = 2 * r + off + 4;
        Bitmap& bitmap  = out.bitmap;
        bitmap.width    = 2 * e + coreW;
        bitmap.height   = 2 * e + coreH + off;
        bitmap.pixels.assign(static_cast<std::size_t>(bitmap.width) * bitmap.height, 0);
        const std::uint32_t rgb = (static_cast<std::uint32_t>(color.r) << 16) | (color.g << 8) | color.b;
        for (int y = 0; y < bitmap.height; ++y)
        {
            for (int x = 0; x < bitmap.width; ++x)
            {
                const double c = Coverage(x + 0.5, y + 0.5, e, e + off, coreW, coreH, r);
                const auto a   = static_cast<std::uint32_t>(std::lround(c * color.a));
                bitmap.pixels[static_cast<std::size_t>(y) * bitmap.width + x] = (a << 24) | rgb;
            }
        }
        BlurBitmap(bitmap, blur);
        // Cut out the card itself.
        for (int y = 0; y < bitmap.height; ++y)
        {
            for (int x = 0; x < bitmap.width; ++x)
            {
                const double inside = Coverage(x + 0.5, y + 0.5, e, e, coreW, coreH, r);
                auto& p             = bitmap.pixels[static_cast<std::size_t>(y) * bitmap.width + x];
                const auto a        = static_cast<std::uint32_t>(std::lround((p >> 24) * (1.0 - inside)));
                p                   = (a << 24) | (p & 0x00FFFFFF);
            }
        }
        out.left = out.right = e;
        out.top              = e;
        out.bottom           = e + off;
        // Corners must hold both the card's curve and the dropped shadow's.
        out.gridLeft = out.gridRight = e + r + 1;
        out.gridTop = out.gridBottom = e + off + r + 1;
        return out;
    }

    ShadowShape CardShadow(double shadowDepth) noexcept
    {
        const double depth = std::clamp(shadowDepth, 0.0, 64.0);
        return ShadowShape{depth / 2, depth / 8};
    }

    ShadowShape SelectionGlow(double shadowDepth) noexcept
    {
        return ShadowShape{std::clamp(shadowDepth / 2, 4.0, 16.0), 0};
    }

    Spring SelectionSpring(double stiffness) noexcept
    {
        // A unit mass on a spring of stiffness k oscillates with period 2π/√k seconds.
        const double k = std::clamp(stiffness, 1.0, 5000.0);
        return Spring{std::clamp(2 * std::numbers::pi / std::sqrt(k) * 1000.0, 20.0, 2000.0), 0.8};
    }

    double Glide::SettleMs(int durationMs) noexcept
    {
        return std::clamp(durationMs * 2.2, 160.0, 700.0);
    }

    void Glide::Jump(double position) noexcept
    {
        m_position = m_target = position;
        m_velocity            = 0;
    }

    void Glide::MoveTo(double target) noexcept
    {
        m_target = target;
    }

    bool Glide::Step(double elapsedMs, double settleMs) noexcept
    {
        // Solved exactly, so the movement is the same at any frame rate. Within 1 % after settleMs.
        const double rate  = 6.6 / std::max(1.0, settleMs);
        const double away  = m_position - m_target;
        const double push  = m_velocity + rate * away;
        const double decay = std::exp(-rate * std::max(0.0, elapsedMs));
        const double next  = (away + push * elapsedMs) * decay;
        m_velocity         = (m_velocity - rate * push * elapsedMs) * decay;
        m_position         = m_target + next;
        if (std::abs(next) < 0.0005 && std::abs(m_velocity) < 0.0005)
            Jump(m_target);
        return Moving();
    }
}
