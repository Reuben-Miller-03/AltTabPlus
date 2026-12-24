#pragma once

#include <Windows.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.WindowModel/Icons.h"
#include "AltTabPlus.WindowModel/WindowInfo.h"

namespace AltTabPlus::Integrations
{
    // One tab of another app's window. Tabs aren't windows: they belong to
    // their parent window and share its monitor, desktop, icon and app.
    struct TabInfo
    {
        std::wstring id; // stable while the tab exists (the UI Automation runtime id, "42.1234.4.0")
        std::wstring title;
        int index     = 0; // position in the tab strip
        bool selected = false;
        std::shared_ptr<const WindowModel::AppIcon> icon; // the site's, from the extension; null = the app's

        bool operator==(const TabInfo&) const = default;
    };

    enum class TabReadStatus : std::uint8_t
    {
        Ok,          // `tabs` is the window's tab list (may be empty)
        Unsupported, // the window has no tab strip we can read (e.g. a browser's app window)
        Failed,      // UI Automation returned an error
        TimedOut,    // the app didn't answer in time
    };

    struct TabReadResult
    {
        TabReadStatus status = TabReadStatus::Unsupported;
        std::vector<TabInfo> tabs;
        std::string error; // for the log and the Tabs settings page
    };

    // What a tab source can do and which windows it reads.
    struct TabSourceInfo
    {
        std::string id;                       // "edge", the key of its tabs.<id> setting
        std::wstring name;                    // "Microsoft Edge"
        std::vector<std::wstring> processes;  // lower-case exe names: L"msedge.exe"
        std::vector<std::wstring> classNames; // top-level window classes it reads (empty = any)
        bool verified      = false;           // its tab strip was checked
        int minimumVersion = 0;               // oldest major version checked (0 = any)
    };

    // How a tab source is doing, for the Tabs settings page.
    enum class TabSourceState : std::uint8_t
    {
        TurnedOff,         // its setting is off, or tabs are off
        NotReadYet,        // on, but no window of it has been read since the start
        Working,           // the last read worked
        NeedsNewerVersion, // the installed version is older than any we checked
        Failed,            // the last read failed or timed out (see lastError)
        Disabled,          // turned off until restart: it threw, kept failing or made no sense
    };

    struct TabSourceStatus
    {
        TabSourceInfo info;
        TabSourceState state = TabSourceState::NotReadYet;
        std::string lastError;
        int version = 0; // the app's major version, once seen
    };

    // Reads and acts on the tabs of one family of apps. Implementations talk to other processes
    // and may block, so they run only on the Integrations thread (TabService); AppliesTo is pure
    // and safe from any thread.
    class ITabSource
    {
    public:
        virtual ~ITabSource()                     = default;
        virtual const TabSourceInfo& Info() const = 0;
        virtual bool AppliesTo(const WindowModel::WindowInfo& window) const;
        virtual TabReadResult ReadTabs(HWND window, std::chrono::milliseconds deadline) = 0;
        // Select the tab in its window (the window itself is activated by the engine).
        virtual bool Activate(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline) = 0;
        virtual bool Close(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline)    = 0;
        // Let go of COM objects (called on the Integrations thread before it stops).
        virtual void Release() {}
    };

    // Browsers add states to a tab's accessible name ("Page - High memory usage - 930 MB",
    // "Page - Audio playing"); the title is the part before them. English names only for now.
    std::wstring CleanTabTitle(std::wstring_view name);

    // The major part of an exe's file version (156 for Edge 156.0.4314.50), 0 if unreadable.
    int ExeMajorVersion(const std::wstring& path);

    // Lower-case file name of an exe path ("C:\…\msedge.exe" → "msedge.exe").
    std::wstring ExeName(std::wstring_view path);
}
