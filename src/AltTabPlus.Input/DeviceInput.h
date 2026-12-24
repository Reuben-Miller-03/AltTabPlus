#pragma once

#include <Windows.h>

#include <functional>
#include <map>
#include <memory>
#include <string_view>

#include "AltTabPlus.Common/MessageThread.h"
#include "Gestures.h"
#include "HidDevice.h"

namespace AltTabPlus::Input
{
    // Touchpad and touch screen swipes and game controllers, from raw input: events only, no
    // polling. A thread of its own ("Devices"), not the input thread, which only owns the hooks and
    // must answer at once; it runs only while something here is turned on. Raw input is a copy:
    // the app in front, and Windows' own gestures, get everything too.
    //
    // Only one can run (raw input goes to one window per process and device type).
    class DeviceInput
    {
    public:
        struct Options
        {
            int touchpadFingers    = 0; // 3 or 4; 0 = off
            int touchScreenFingers = 0;
            bool gamepad           = false;
            bool Any() const noexcept { return touchpadFingers != 0 || touchScreenFingers != 0 || gamepad; }
            bool operator==(const Options&) const = default;
        };
        // Both are called on the Devices thread.
        struct Callbacks
        {
            std::function<void(std::string_view commandId)> command;
            std::function<bool()> switcherOpen;
        };

        explicit DeviceInput(Callbacks callbacks);
        ~DeviceInput();
        DeviceInput(const DeviceInput&)            = delete;
        DeviceInput& operator=(const DeviceInput&) = delete;

        // Starts, changes or stops listening. Call from one thread.
        void SetOptions(const Options& options);
        void Stop() { SetOptions({}); }

    private:
        struct Device
        {
            std::unique_ptr<HidDevice> hid; // null: not one we read
            TouchFrames frames;
            SwipeTracker swipe;
            GamepadNavigator gamepad;
        };

        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
        bool OnStart();
        void OnStop();
        void Register(const Options& options);
        void OnInput(HRAWINPUT input);
        void OnReport(Device& device, const BYTE* report, DWORD size);
        void OnTimer();
        void ScheduleRepeat();
        Device& DeviceFor(HANDLE handle);
        void Run(const std::vector<std::string_view>& commands);

        Callbacks m_callbacks;
        Options m_options; // the caller's thread
        Common::MessageThread m_thread{"Devices"};

        // The Devices thread only.
        HWND m_window = nullptr;
        Options m_active;
        std::map<HANDLE, Device> m_devices;
        std::vector<BYTE> m_buffer;
    };
}
