#pragma once

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "AltTabPlus.Common/PipeServer.h"
#include "ExtensionProtocol.h"
#include "NativeMessaging.h"
#include "Tabs.h"

namespace AltTabPlus::Integrations
{
    // The app's end of the browser extension provider. Each browser
    // profile with the extension starts one AltTabPlus.TabHost.exe, which connects here over a
    // message-mode named pipe (Common::PipeServer) and passes the extension's messages on. The
    // bridge keeps each browser's latest window and tab lists, pairs its windows with real windows
    // (MatchBrowserWindows), and sends commands back.
    //
    // Threading: the pipe server's "Extension" thread, asleep while idle. `onChanged` is called on
    // that thread with the windows whose tabs changed (post it to your own). Lookups and commands
    // are safe from any thread; a command waits at most half a second for the pipe.
    //
    // Security: the pipe server's (this user only, local only), and a client must be the host exe
    // (by file name) or it's disconnected. Everything received is parsed with caps.
    class ExtensionBridge
    {
    public:
        struct Options
        {
            BridgeNames names        = DefaultBridgeNames();
            std::wstring hostExeName = kNativeHostExe; // what a client process must be
            bool icons               = false;          // ask browsers for their sites' icons
            bool addresses           = false;          // ask browsers for their tabs' addresses
        };
        using ChangedCallback = std::function<void(std::vector<HWND> windows)>;

        explicit ExtensionBridge(Options options);
        ExtensionBridge() : ExtensionBridge(Options{}) {}
        ~ExtensionBridge();
        ExtensionBridge(const ExtensionBridge&)            = delete;
        ExtensionBridge& operator=(const ExtensionBridge&) = delete;

        bool Start(ChangedCallback onChanged);
        void Stop();

        // Whether the extension reported this window (any thread).
        bool Has(HWND window) const;
        TabReadResult Tabs(HWND window) const;
        // The web addresses of a window's tabs in strip order; empty unless asked for.
        std::vector<std::string> Addresses(HWND window) const;
        // Changes what browsers send, for those connected now too (any thread).
        void SetOptions(bool icons, bool addresses);
        bool Activate(HWND window, const std::wstring& tabId);
        bool Close(HWND window, const std::wstring& tabId);
        std::size_t Connections() const { return m_server.Connections(); }

        // The "ready" event's handle, for Crash::AddEmergencyCleanup (reset it so hosts don't
        // keep trying a pipe that's gone). Null while stopped.
        HANDLE ReadyEvent() const noexcept { return m_server.ReadyEvent(); }

    private:
        struct Browser // one connected host (Extension thread)
        {
            DWORD pid = 0;
            std::wstring exe;
            std::map<std::int64_t, HWND> match; // extension window id → window
            bool editor = false;                // one connection per window, not per browser profile
            std::map<std::string, std::shared_ptr<const WindowModel::AppIcon>> icons; // by key
        };
        struct Entry
        {
            std::uint64_t client  = 0;
            std::int64_t windowId = 0;
            std::vector<BrowserTab> tabs;
            std::vector<std::shared_ptr<const WindowModel::AppIcon>> icons; // one per tab, may be null
        };

        bool Accept(DWORD pid) const;
        void OnMessage(std::uint64_t client, const std::string& message);
        void OnDisconnected(std::uint64_t client);
        std::vector<HWND> Forget(std::uint64_t client); // under m_mutex
        bool Lookup(HWND window, const std::wstring& tabId, Entry& entry, std::int64_t& tab) const;

        Options m_options;
        ChangedCallback m_onChanged;
        std::map<std::uint64_t, Browser> m_browsers; // Extension thread only
        mutable std::mutex m_mutex;                  // guards m_windows and the options in use
        std::map<HWND, Entry> m_windows;
        Common::PipeServer m_server; // last: stopped first, before the state its callbacks use
    };

    // Reads tabs from the bridge: instant, no UI Automation. Applies only to windows the
    // extension reported, so the UI Automation sources still cover browsers without it.
    class ExtensionTabSource final : public ITabSource
    {
    public:
        explicit ExtensionTabSource(std::shared_ptr<ExtensionBridge> bridge);
        const TabSourceInfo& Info() const override { return m_info; }
        bool AppliesTo(const WindowModel::WindowInfo& window) const override;
        TabReadResult ReadTabs(HWND window, std::chrono::milliseconds deadline) override;
        bool Activate(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline) override;
        bool Close(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline) override;

    private:
        TabSourceInfo m_info;
        std::shared_ptr<ExtensionBridge> m_bridge;
    };

    TabSourceInfo ExtensionTabSourceInfo();

    // The browser's visible top-level windows, for MatchBrowserWindows. Never call it for windows
    // of your own process from a thread their thread may be waiting on: reading your own window's
    // caption sends it a message (another process's is read without one).
    std::vector<WindowCandidate> TopLevelWindowsOf(DWORD pid);
}
