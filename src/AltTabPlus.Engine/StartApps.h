#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Palette.h"

namespace AltTabPlus::Engine
{
    // Whether an item of the Start menu's app list is worth offering in the palette: no
    // uninstallers, read-me files, help files or web links.
    bool IsLaunchableApp(const std::wstring& name, const std::wstring& id);

    // Every app in the Start menu (the shell's Apps folder: desktop and Store apps), with the id
    // LaunchApp starts it by. Takes tens to hundreds of milliseconds; any thread (it sets up COM).
    std::vector<LaunchableApp> ListStartApps();

    // The app list, scanned in the background so the palette never waits for the shell. Get()
    // returns what's known (empty until the first scan finishes) and starts a new scan when the
    // last one is older than `maxAge`, so newly installed apps turn up the next time.
    class StartAppsCache
    {
    public:
        explicit StartAppsCache(std::chrono::seconds maxAge = std::chrono::seconds(60)) : m_maxAge(maxAge) {}
        ~StartAppsCache();
        StartAppsCache(const StartAppsCache&)            = delete;
        StartAppsCache& operator=(const StartAppsCache&) = delete;

        std::vector<LaunchableApp> Get();
        void Refresh(); // start a scan now unless one is running

    private:
        std::chrono::seconds m_maxAge;
        std::mutex m_lock;
        std::vector<LaunchableApp> m_apps;
        std::chrono::steady_clock::time_point m_scannedAt{};
        bool m_scanned = false;
        std::atomic<bool> m_running{false};
        std::thread m_worker;
    };
}
