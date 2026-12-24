#pragma once

#include <Windows.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.WindowModel/WindowInfo.h"
#include "StateSnapshot.h"

namespace AltTabPlus::Engine
{
    // A window that was closed. Its document can't come back; its app can.
    struct ClosedWindow
    {
        std::wstring title;
        std::wstring appKey;  // AppKey at the time (AUMID or exe path)
        std::wstring appName; // what the switcher called the app
        std::wstring exePath;
        std::wstring appUserModelId;
        std::wstring processName;
        int monitorNumber = 0;
        std::wstring monitorName;
        RECT bounds{}; // where it was, physical pixels
        bool maximized = false;
        std::chrono::system_clock::time_point closedAt{};
        bool operator==(const ClosedWindow& other) const;
    };

    // The most recently closed windows, newest first, at most kCapacity. In memory always; in
    // history.json (local data folder, never synced) when history.persist is on. Engine thread.
    class ClosedHistory
    {
    public:
        static constexpr std::size_t kCapacity = 30;

        // Windows whose app can't be started again (no exe path or AUMID) aren't kept. Closing
        // the same window title of the same app again replaces the older entry.
        void Add(ClosedWindow window);
        const std::vector<ClosedWindow>& Items() const noexcept { return m_items; }
        void Clear() { m_items.clear(); }
        bool Empty() const noexcept { return m_items.empty(); }

        Settings::Json ToJson() const;
        static ClosedHistory FromJson(const Settings::Json& json);
        static ClosedHistory Load(const std::filesystem::path& file); // missing or broken: empty
        bool Save(const std::filesystem::path& file) const;

    private:
        std::vector<ClosedWindow> m_items;
    };

    // What the tracker knew about a window when it closed.
    ClosedWindow ToClosedWindow(const WindowModel::WindowInfo& window, std::wstring appName,
                                std::chrono::system_clock::time_point closedAt);

    // Switcher entries for the closed windows (kind Closed): the old title, "Start <app>" as the
    // app name, and a PaletteItem that starts the app.
    std::vector<SwitcherEntry> BuildClosedEntries(const ClosedHistory& history);
}
