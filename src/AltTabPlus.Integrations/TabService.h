#pragma once

#include <Windows.h>

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "AltTabPlus.Common/MessageThread.h"
#include "Backoff.h"
#include "Tabs.h"

namespace AltTabPlus::Integrations
{
    // The Integrations thread: owns the tab sources and everything
    // that talks to other apps' UI. The engine asks and never waits; answers come back through
    // `onRead`, called on this thread (post them to your own). Every request has a deadline, and
    // an app that times out three times in a row is skipped for 5 minutes. COM is initialised
    // as MTA here. Idle means blocked on its message queue: no timers, no polling, no UIA events.
    //
    // Start it only while tabs are on; stopping releases every COM object on the thread.
    class TabService
    {
    public:
        struct Options
        {
            std::chrono::milliseconds deadline{150};
            int failuresAllowed = 3;
            std::chrono::seconds pause{300};
        };
        // Called on the Integrations thread with each read's result. `justUsed` is passed through
        // from Read.
        using ReadCallback = std::function<void(HWND window, TabReadResult result, bool justUsed)>;

        TabService(std::vector<std::unique_ptr<ITabSource>> sources, Options options);
        explicit TabService(std::vector<std::unique_ptr<ITabSource>> sources)
            : TabService(std::move(sources), Options{})
        {
        }
        ~TabService();
        TabService(const TabService&)            = delete;
        TabService& operator=(const TabService&) = delete;

        bool Start(ReadCallback onRead);
        void Stop();
        bool IsRunning() const noexcept { return m_thread.IsRunning(); }

        // The source that reads this window, or null. Pure; any thread.
        const ITabSource* SourceFor(const WindowModel::WindowInfo& window) const;

        // Queue work (any thread). A window already waiting for a read isn't queued twice.
        void Read(const WindowModel::WindowInfo& window, bool justUsed);
        void Activate(const WindowModel::WindowInfo& window, std::wstring tabId);
        void Close(const WindowModel::WindowInfo& window, std::wstring tabId);

        // For tests: waits until everything queued so far has run.
        void Flush();

        // How each source is doing (any thread).
        std::vector<TabSourceStatus> Status() const;

    private:
        ITabSource* MutableSourceFor(const WindowModel::WindowInfo& window) const;

        std::vector<std::unique_ptr<ITabSource>> m_sources;
        Options m_options;
        ReadCallback m_onRead;
        Backoff m_backoff; // Integrations thread
        std::mutex m_pendingMutex;
        std::set<HWND> m_pending;
        mutable std::mutex m_statusMutex;
        std::vector<TabSourceStatus> m_status;  // one per source, same order
        std::map<std::wstring, int> m_versions; // exe path → major version (Integrations thread)
        void Note(const ITabSource* source, TabSourceState state, std::string error, int version);
        void ReadNow(ITabSource* source, HWND hwnd, const std::wstring& app, bool justUsed);
        // Integration recovery: a source that throws, keeps failing or
        // returns nonsense is off for this app until restart.
        static std::string Implausible(const std::vector<TabInfo>& tabs); // "" = fine
        bool Disabled(const ITabSource* source) const;
        void Disable(const ITabSource* source, const std::string& why, int version);
        std::set<const ITabSource*> m_disabled;    // guarded by m_statusMutex
        std::map<const ITabSource*, int> m_pauses; // back-off pauses so far (Integrations thread)
        Common::MessageThread m_thread{"Integrations"};
    };

    // A tab source for tests: tabs set by the test, calls recorded, optional delay and failure.
    class FakeTabSource final : public ITabSource
    {
    public:
        explicit FakeTabSource(TabSourceInfo info) : m_info(std::move(info)) {}
        const TabSourceInfo& Info() const override { return m_info; }
        TabReadResult ReadTabs(HWND window, std::chrono::milliseconds deadline) override;
        bool Activate(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline) override;
        bool Close(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline) override;

        void SetTabs(HWND window, std::vector<TabInfo> tabs);
        void SetResult(TabReadStatus status); // Ok = return the tabs set
        std::vector<std::string> Calls();     // "read", "activate <id>", "close <id>"
        std::chrono::milliseconds delay{0};   // each call takes this long
        bool throwOnRead = false;             // ReadTabs throws (integration recovery tests)

    private:
        TabSourceInfo m_info;
        std::mutex m_mutex;
        std::vector<std::pair<HWND, std::vector<TabInfo>>> m_tabs;
        TabReadStatus m_status = TabReadStatus::Ok;
        std::vector<std::string> m_calls;
    };
}
