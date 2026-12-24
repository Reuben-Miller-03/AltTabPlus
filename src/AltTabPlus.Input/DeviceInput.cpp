#include "DeviceInput.h"

#include <hidusage.h>

#include <algorithm>
#include <iterator>

#include "AltTabPlus.Common/Log.h"

namespace AltTabPlus::Input
{
    namespace
    {
        constexpr wchar_t kWindowClass[]  = L"AltTabPlus.Devices";
        constexpr UINT_PTR kRepeatTimer   = 1;
        constexpr USAGE kTouchScreenUsage = 0x04;
        constexpr USAGE kTouchpadUsage    = 0x05;
    }

    DeviceInput::DeviceInput(Callbacks callbacks) : m_callbacks(std::move(callbacks)) {}

    DeviceInput::~DeviceInput()
    {
        Stop();
    }

    void DeviceInput::SetOptions(const Options& options)
    {
        if (options == m_options)
            return;
        m_options = options;
        if (!options.Any())
        {
            m_thread.Stop();
            return;
        }
        if (!m_thread.IsRunning())
        {
            Common::MessageThread::Callbacks callbacks;
            callbacks.onStart = [this] { return OnStart(); };
            callbacks.onStop  = [this] { OnStop(); };
            if (!m_thread.Start(std::move(callbacks)))
            {
                ATP_LOG_WARN("Devices: couldn't listen to touchpads and controllers");
                m_options = {};
                return;
            }
        }
        m_thread.Post([this, options] { Register(options); });
    }

    bool DeviceInput::OnStart()
    {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc   = &DeviceInput::WindowProc;
        windowClass.hInstance     = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = kWindowClass;
        RegisterClassW(&windowClass); // fails when registered before, which is fine
        m_window =
            CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, windowClass.hInstance, this);
        return m_window != nullptr;
    }

    void DeviceInput::OnStop()
    {
        Register({});
        if (m_window)
            DestroyWindow(m_window);
        m_window = nullptr;
        m_devices.clear();
    }

    void DeviceInput::Register(const Options& options)
    {
        const auto set = [this](USHORT page, USHORT usage, bool on, bool was)
        {
            if (on == was)
                return;
            // INPUTSINK: also while another app is in front, which is always the case here.
            RAWINPUTDEVICE device{page, usage,
                                  static_cast<DWORD>(on ? RIDEV_INPUTSINK | RIDEV_DEVNOTIFY : RIDEV_REMOVE),
                                  on ? m_window : nullptr};
            if (!RegisterRawInputDevices(&device, 1, sizeof(device)))
                ATP_LOG_WARN("Devices: raw input registration failed for {:#x}/{:#x} ({})", page, usage,
                             GetLastError());
        };
        set(HID_USAGE_PAGE_DIGITIZER, kTouchpadUsage, options.touchpadFingers != 0, m_active.touchpadFingers != 0);
        set(HID_USAGE_PAGE_DIGITIZER, kTouchScreenUsage, options.touchScreenFingers != 0,
            m_active.touchScreenFingers != 0);
        set(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_GAMEPAD, options.gamepad, m_active.gamepad);
        m_active = options;
        m_devices.clear(); // read again with the new options when they next report
    }

    LRESULT CALLBACK DeviceInput::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            SetWindowLongPtrW(
                hwnd, GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams));
        }
        if (auto* self = reinterpret_cast<DeviceInput*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA)))
        {
            switch (message)
            {
            case WM_INPUT: self->OnInput(reinterpret_cast<HRAWINPUT>(lParam)); break; // then DefWindowProc
            case WM_INPUT_DEVICE_CHANGE:
                if (wParam == GIDC_REMOVAL)
                    self->m_devices.erase(reinterpret_cast<HANDLE>(lParam));
                return 0;
            case WM_TIMER: self->OnTimer(); return 0;
            default:       break;
            }
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    DeviceInput::Device& DeviceInput::DeviceFor(HANDLE handle)
    {
        const auto [it, added] = m_devices.try_emplace(handle);
        Device& device         = it->second;
        if (added)
        {
            device.hid = HidDevice::Open(handle);
            if (device.hid)
            {
                device.swipe.SetFingers(device.hid->Type() == HidDevice::Kind::TouchScreen ? m_active.touchScreenFingers
                                                                                           : m_active.touchpadFingers);
                ATP_LOG_INFO("Devices: {}", device.hid->Describe());
            }
        }
        return device;
    }

    void DeviceInput::OnInput(HRAWINPUT input)
    {
        UINT size = 0;
        if (GetRawInputData(input, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0 || size == 0)
            return;
        // RAWINPUT needs its natural alignment, which the vector's allocation has.
        if (m_buffer.size() < size)
            m_buffer.resize(size);
        if (GetRawInputData(input, RID_INPUT, m_buffer.data(), &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
            return;
        const auto* raw = reinterpret_cast<const RAWINPUT*>(m_buffer.data());
        if (raw->header.dwType != RIM_TYPEHID)
            return;
        Device& device = DeviceFor(raw->header.hDevice);
        if (!device.hid)
            return;
        const RAWHID& hid      = raw->data.hid;
        const std::size_t room = size - offsetof(RAWINPUT, data.hid.bRawData);
        for (DWORD i = 0; i < hid.dwCount; ++i)
        {
            if (static_cast<std::size_t>(i + 1) * hid.dwSizeHid > room)
                break;
            OnReport(device, hid.bRawData + static_cast<std::size_t>(i) * hid.dwSizeHid, hid.dwSizeHid);
        }
    }

    void DeviceInput::OnReport(Device& device, const BYTE* report, DWORD size)
    {
        const bool open = m_callbacks.switcherOpen();
        if (device.hid->Type() == HidDevice::Kind::Gamepad)
        {
            if (const auto state = device.hid->ReadGamepad(report, size))
            {
                const auto commands = device.gamepad.Process(*state, open, GamepadNavigator::Clock::now());
                if (!commands.empty())
                    ScheduleRepeat();
                Run(commands);
            }
            return;
        }
        if (const auto touch = device.hid->ReadTouch(report, size))
        {
            if (const auto fingers = device.frames.Add(touch->contactCount, touch->touching, touch->slots))
                Run(device.swipe.Process(*fingers, open));
        }
    }

    void DeviceInput::OnTimer()
    {
        KillTimer(m_window, kRepeatTimer);
        const bool open = m_callbacks.switcherOpen();
        const auto now  = GamepadNavigator::Clock::now();
        for (auto& [handle, device] : m_devices)
            Run(device.gamepad.Tick(open, now));
        ScheduleRepeat();
    }

    // One timer, set only while a direction is held on an open switcher.
    void DeviceInput::ScheduleRepeat()
    {
        std::optional<GamepadNavigator::Clock::time_point> next;
        for (const auto& [handle, device] : m_devices)
        {
            if (const auto repeat = device.gamepad.NextRepeat(); repeat && (!next || *repeat < *next))
                next = repeat;
        }
        if (!next)
        {
            KillTimer(m_window, kRepeatTimer);
            return;
        }
        const auto wait = std::chrono::ceil<std::chrono::milliseconds>(*next - GamepadNavigator::Clock::now()).count();
        SetTimer(m_window, kRepeatTimer, static_cast<UINT>(std::clamp<long long>(wait, 10, 1000)), nullptr);
    }

    void DeviceInput::Run(const std::vector<std::string_view>& commands)
    {
        for (const auto command : commands)
            m_callbacks.command(command);
    }
}
