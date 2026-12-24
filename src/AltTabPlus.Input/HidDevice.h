#pragma once

#include <Windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Gestures.h"

namespace AltTabPlus::Input
{
    // Reads the reports of one touchpad, touch screen or game controller, from what its HID
    // descriptor says (hidpi.h). Not a device handle: it works on the bytes raw input delivers.
    class HidDevice
    {
    public:
        enum class Kind : std::uint8_t
        {
            Touchpad,
            TouchScreen,
            Gamepad,
        };

        // A raw input device; null if it isn't one of these or can't be read.
        static std::unique_ptr<HidDevice> Open(HANDLE rawDevice);

        // Whether one of these is connected now. For showing what a setting needs; cheap enough
        // for a page, not for a hot path.
        static bool IsConnected(Kind kind);

        Kind Type() const noexcept { return m_kind; }
        std::string Describe() const;

        struct TouchReport
        {
            int contactCount = 0; // as reported: 0 = belongs to the frame before
            int slots        = 0; // contacts this report has room for
            std::vector<TouchContact> touching;
        };
        std::optional<TouchReport> ReadTouch(const BYTE* report, DWORD size);
        std::optional<GamepadState> ReadGamepad(const BYTE* report, DWORD size);

    private:
        struct Axis
        {
            LONG minimum = 0;
            double scale = 1; // to mm, or 1 / range
        };
        struct Slot
        {
            USHORT collection = 0;
            Axis x, y;
        };
        bool Load(HANDLE rawDevice);

        Kind m_kind = Kind::Touchpad;
        std::vector<BYTE> m_preparsed;
        std::vector<Slot> m_slots;
        Axis m_stickX, m_stickY;
        LONG m_rangeX = 0, m_rangeY = 0;
        LONG m_hatMinimum = 0, m_hatMaximum = 0;
        bool m_hasHat = false, m_hasStick = false;
        const std::uint32_t* m_buttonMap = nullptr; // HID button number - 1 → GamepadState::Button
    };
}
