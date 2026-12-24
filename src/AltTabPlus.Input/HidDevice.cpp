#include "HidDevice.h"

#include <hidsdi.h>

#include <algorithm>
#include <array>
#include <cmath>

#pragma comment(lib, "hid.lib")
#pragma comment(lib, "user32.lib")

namespace AltTabPlus::Input
{
    namespace
    {
        constexpr USAGE kButtonPage = 0x09;
        constexpr USAGE kHatSwitch  = 0x39;

        constexpr USAGE kTouchScreen  = 0x04;
        constexpr USAGE kTouchpad     = 0x05;
        constexpr USAGE kTip          = 0x42;
        constexpr USAGE kConfidence   = 0x47;
        constexpr USAGE kContactId    = 0x51;
        constexpr USAGE kContactCount = 0x54;

        // Microsoft's mapping for Xbox controllers seen as HID (learn.microsoft.com, "DirectInput
        // and XUSB Devices"), and Sony's for the DualShock 4 and DualSense.
        constexpr std::array<std::uint32_t, 16> kXboxButtons = {
            GamepadState::South, GamepadState::East,  GamepadState::West, GamepadState::North,
            GamepadState::Left,  GamepadState::Right, GamepadState::View, GamepadState::Menu};
        constexpr std::array<std::uint32_t, 16> kSonyButtons = {GamepadState::West,
                                                                GamepadState::South,
                                                                GamepadState::East,
                                                                GamepadState::North,
                                                                GamepadState::Left,
                                                                GamepadState::Right,
                                                                0,
                                                                0,
                                                                GamepadState::View,
                                                                GamepadState::Menu};
        constexpr DWORD kSony                                = 0x054C;

        PHIDP_PREPARSED_DATA Data(const std::vector<BYTE>& preparsed)
        {
            return reinterpret_cast<PHIDP_PREPARSED_DATA>(const_cast<BYTE*>(preparsed.data()));
        }

        // The control's physical size in millimetres, or 0 when the device doesn't say.
        double Millimetres(const HIDP_VALUE_CAPS& caps)
        {
            const double perUnit = (caps.Units & 0xF) == 1   ? 10.0 // centimetres
                                   : (caps.Units & 0xF) == 3 ? 25.4 // inches
                                                             : 0.0;
            int exponent         = static_cast<int>(caps.UnitsExp & 0xF); // a signed nibble
            if (exponent > 7)
                exponent -= 16;
            const double size =
                (static_cast<double>(caps.PhysicalMax) - caps.PhysicalMin) * std::pow(10.0, exponent) * perUnit;
            // Outside this it's a descriptor with made-up numbers.
            return size >= 20 && size <= 2000 ? size : 0;
        }

        std::optional<LONG> Value(const std::vector<BYTE>& preparsed, USAGE page, USHORT collection, USAGE usage,
                                  const BYTE* report, DWORD size)
        {
            ULONG value = 0;
            if (HidP_GetUsageValue(HidP_Input, page, collection, usage, &value, Data(preparsed),
                                   reinterpret_cast<PCHAR>(const_cast<BYTE*>(report)), size) != HIDP_STATUS_SUCCESS)
                return std::nullopt;
            return static_cast<LONG>(value);
        }

        // The buttons down on a page: up to 32 at once is more than any of these has.
        ULONG Buttons(const std::vector<BYTE>& preparsed, USAGE page, USHORT collection, const BYTE* report, DWORD size,
                      std::array<USAGE, 32>& usages)
        {
            ULONG count = static_cast<ULONG>(usages.size());
            if (HidP_GetUsages(HidP_Input, page, collection, usages.data(), &count, Data(preparsed),
                               reinterpret_cast<PCHAR>(const_cast<BYTE*>(report)), size) != HIDP_STATUS_SUCCESS)
                return 0;
            return count;
        }
    }

    std::unique_ptr<HidDevice> HidDevice::Open(HANDLE rawDevice)
    {
        auto device = std::make_unique<HidDevice>();
        return device->Load(rawDevice) ? std::move(device) : nullptr;
    }

    bool HidDevice::IsConnected(Kind kind)
    {
        UINT count = 0;
        if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0)
            return false;
        std::vector<RAWINPUTDEVICELIST> devices(count);
        count = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
        if (count == static_cast<UINT>(-1))
            return false;
        devices.resize(count);
        return std::any_of(devices.begin(), devices.end(),
                           [kind](const RAWINPUTDEVICELIST& device)
                           {
                               const auto opened = device.dwType == RIM_TYPEHID ? Open(device.hDevice) : nullptr;
                               return opened && opened->Type() == kind;
                           });
    }

    bool HidDevice::Load(HANDLE rawDevice)
    {
        RID_DEVICE_INFO info{};
        info.cbSize = sizeof(info);
        UINT size   = sizeof(info);
        if (GetRawInputDeviceInfoW(rawDevice, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1) ||
            info.dwType != RIM_TYPEHID)
            return false;
        const bool digitizer = info.hid.usUsagePage == HID_USAGE_PAGE_DIGITIZER;
        if (digitizer && info.hid.usUsage == kTouchpad)
            m_kind = Kind::Touchpad;
        else if (digitizer && info.hid.usUsage == kTouchScreen)
            m_kind = Kind::TouchScreen;
        else if (info.hid.usUsagePage == HID_USAGE_PAGE_GENERIC && info.hid.usUsage == HID_USAGE_GENERIC_GAMEPAD)
            m_kind = Kind::Gamepad;
        else
            return false;

        size = 0;
        GetRawInputDeviceInfoW(rawDevice, RIDI_PREPARSEDDATA, nullptr, &size);
        if (size == 0)
            return false;
        m_preparsed.resize(size);
        if (GetRawInputDeviceInfoW(rawDevice, RIDI_PREPARSEDDATA, m_preparsed.data(), &size) == static_cast<UINT>(-1))
            return false;
        HIDP_CAPS caps{};
        if (HidP_GetCaps(Data(m_preparsed), &caps) != HIDP_STATUS_SUCCESS)
            return false;
        USHORT count = caps.NumberInputValueCaps;
        std::vector<HIDP_VALUE_CAPS> values(count);
        if (count == 0 ||
            HidP_GetValueCaps(HidP_Input, values.data(), &count, Data(m_preparsed)) != HIDP_STATUS_SUCCESS)
            return false;
        values.resize(count);
        const auto usageOf = [](const HIDP_VALUE_CAPS& v) { return v.IsRange ? v.Range.UsageMin : v.NotRange.Usage; };

        if (m_kind == Kind::Gamepad)
        {
            for (const auto& value : values)
            {
                if (value.UsagePage != HID_USAGE_PAGE_GENERIC)
                    continue;
                // A 16-bit axis from 0 to 65535 is often written as 0 to -1.
                const LONG range = value.LogicalMax > value.LogicalMin
                                       ? value.LogicalMax - value.LogicalMin
                                       : static_cast<LONG>((1ull << std::min<USHORT>(value.BitSize, 30)) - 1);
                switch (usageOf(value))
                {
                case HID_USAGE_GENERIC_X:
                    m_stickX.minimum = value.LogicalMin;
                    m_rangeX         = range;
                    m_hasStick       = true;
                    break;
                case HID_USAGE_GENERIC_Y:
                    m_stickY.minimum = value.LogicalMin;
                    m_rangeY         = range;
                    break;
                case kHatSwitch:
                    m_hatMinimum = value.LogicalMin;
                    m_hatMaximum = value.LogicalMax;
                    m_hasHat     = true;
                    break;
                default: break;
                }
            }
            wchar_t name[512]{};
            UINT length = static_cast<UINT>(std::size(name));
            GetRawInputDeviceInfoW(rawDevice, RIDI_DEVICENAME, name, &length);
            // "IG_" in the name is Microsoft's documented mark of an XInput controller.
            const bool xbox = std::wstring_view(name).find(L"IG_") != std::wstring_view::npos;
            m_buttonMap     = xbox ? kXboxButtons.data() : info.hid.dwVendorId == kSony ? kSonyButtons.data() : nullptr;
            return m_buttonMap && (m_hasHat || m_hasStick);
        }

        // One slot per finger: the collections that have a contact's X and Y.
        for (const auto& value : values)
        {
            if (value.UsagePage != HID_USAGE_PAGE_GENERIC || usageOf(value) != HID_USAGE_GENERIC_X ||
                value.LogicalMax <= value.LogicalMin)
                continue;
            const auto y = std::find_if(values.begin(), values.end(),
                                        [&](const HIDP_VALUE_CAPS& other)
                                        {
                                            return other.UsagePage == HID_USAGE_PAGE_GENERIC &&
                                                   usageOf(other) == HID_USAGE_GENERIC_Y &&
                                                   other.LinkCollection == value.LinkCollection &&
                                                   other.LogicalMax > other.LogicalMin;
                                        });
            if (y == values.end())
                continue;
            Slot slot;
            slot.collection = value.LinkCollection;
            slot.x.minimum  = value.LogicalMin;
            slot.y.minimum  = y->LogicalMin;
            // Without a size, take a usual touchpad's width; its dots are square.
            const double width  = Millimetres(value);
            const double height = Millimetres(*y);
            slot.x.scale        = (width > 0 ? width : 100.0) / (value.LogicalMax - value.LogicalMin);
            slot.y.scale        = height > 0 ? height / (y->LogicalMax - y->LogicalMin) : slot.x.scale;
            m_slots.push_back(slot);
        }
        return !m_slots.empty();
    }

    std::string HidDevice::Describe() const
    {
        switch (m_kind)
        {
        case Kind::Touchpad:    return "touchpad, " + std::to_string(m_slots.size()) + " finger(s) per report";
        case Kind::TouchScreen: return "touch screen, " + std::to_string(m_slots.size()) + " finger(s) per report";
        default:                return m_buttonMap == kSonyButtons.data() ? "PlayStation controller" : "Xbox controller";
        }
    }

    std::optional<HidDevice::TouchReport> HidDevice::ReadTouch(const BYTE* report, DWORD size)
    {
        const auto count = Value(m_preparsed, HID_USAGE_PAGE_DIGITIZER, 0, kContactCount, report, size);
        if (!count)
            return std::nullopt; // another report of the device (e.g. its mouse mode)
        TouchReport result;
        result.contactCount = *count;
        result.slots        = static_cast<int>(m_slots.size());
        std::array<USAGE, 32> pressed{};
        for (const Slot& slot : m_slots)
        {
            const ULONG buttons =
                Buttons(m_preparsed, HID_USAGE_PAGE_DIGITIZER, slot.collection, report, size, pressed);
            const auto end = pressed.begin() + buttons;
            if (std::find(pressed.begin(), end, kTip) == end)
                continue;
            // Touchpads mark a resting palm by leaving Confidence out; touch screens needn't have it.
            if (m_kind == Kind::Touchpad && std::find(pressed.begin(), end, kConfidence) == end)
                continue;
            const auto id = Value(m_preparsed, HID_USAGE_PAGE_DIGITIZER, slot.collection, kContactId, report, size);
            const auto x =
                Value(m_preparsed, HID_USAGE_PAGE_GENERIC, slot.collection, HID_USAGE_GENERIC_X, report, size);
            const auto y =
                Value(m_preparsed, HID_USAGE_PAGE_GENERIC, slot.collection, HID_USAGE_GENERIC_Y, report, size);
            if (!x || !y)
                continue;
            result.touching.push_back({static_cast<std::uint32_t>(id.value_or(0)), (*x - slot.x.minimum) * slot.x.scale,
                                       (*y - slot.y.minimum) * slot.y.scale});
        }
        return result;
    }

    std::optional<GamepadState> HidDevice::ReadGamepad(const BYTE* report, DWORD size)
    {
        GamepadState state;
        std::array<USAGE, 32> pressed{};
        const ULONG count = Buttons(m_preparsed, kButtonPage, 0, report, size, pressed);
        for (ULONG i = 0; i < count; ++i)
        {
            if (pressed[i] >= 1 && pressed[i] <= kXboxButtons.size())
                state.buttons |= m_buttonMap[pressed[i] - 1];
        }
        if (m_hasHat)
        {
            // Eight directions clockwise from up; anything outside the range is "let go".
            const auto hat = Value(m_preparsed, HID_USAGE_PAGE_GENERIC, 0, kHatSwitch, report, size);
            if (hat && *hat >= m_hatMinimum && *hat <= m_hatMaximum)
            {
                const LONG direction = *hat - m_hatMinimum;
                state.x              = direction >= 1 && direction <= 3 ? 1 : direction >= 5 && direction <= 7 ? -1 : 0;
                state.y              = direction >= 3 && direction <= 5 ? 1 : direction == 7 || direction <= 1 ? -1 : 0;
                if (state.x != 0 && state.y != 0)
                    state.y = 0; // a corner: sideways, which is how the list runs
            }
        }
        if (m_hasStick && state.x == 0 && state.y == 0 && m_rangeX > 0 && m_rangeY > 0)
        {
            const auto axis = [&](USAGE usage, LONG minimum, LONG range)
            {
                const auto value = Value(m_preparsed, HID_USAGE_PAGE_GENERIC, 0, usage, report, size);
                return value ? (static_cast<double>(*value) - minimum) / range * 2 - 1 : 0.0;
            };
            const double x = axis(HID_USAGE_GENERIC_X, m_stickX.minimum, m_rangeX);
            const double y = axis(HID_USAGE_GENERIC_Y, m_stickY.minimum, m_rangeY);
            // Well past the dead zone: this is a choice between directions, not aiming.
            constexpr double kPushed = 0.6;
            if (std::abs(x) >= kPushed && std::abs(x) >= std::abs(y))
                state.x = x < 0 ? -1 : 1;
            else if (std::abs(y) >= kPushed)
                state.y = y < 0 ? -1 : 1;
        }
        return state;
    }
}
