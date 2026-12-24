#include "TabService.h"

#include <objbase.h>

#include <future>
#include <stdexcept>
#include <thread>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"

#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::Integrations
{
    TabService::TabService(std::vector<std::unique_ptr<ITabSource>> sources, Options options)
        : m_sources(std::move(sources)), m_options(options), m_backoff(options.failuresAllowed, options.pause)
    {
        for (const auto& source : m_sources)
            m_status.push_back({source->Info(), TabSourceState::NotReadYet, {}, 0});
    }

    std::vector<TabSourceStatus> TabService::Status() const
    {
        std::lock_guard lock(m_statusMutex);
        return m_status;
    }

    void TabService::Note(const ITabSource* source, TabSourceState state, std::string error, int version)
    {
        std::lock_guard lock(m_statusMutex);
        for (std::size_t i = 0; i < m_sources.size(); ++i)
        {
            if (m_sources[i].get() == source)
            {
                m_status[i].state     = state;
                m_status[i].lastError = std::move(error);
                if (version)
                    m_status[i].version = version;
            }
        }
    }

    TabService::~TabService()
    {
        Stop();
    }

    bool TabService::Start(ReadCallback onRead)
    {
        if (m_thread.IsRunning())
            return true;
        m_onRead = std::move(onRead);
        return m_thread.Start({.onStart = [] { return SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)); },
                               .onStop =
                                   [this]
                               {
                                   for (auto& source : m_sources)
                                       source->Release();
                                   CoUninitialize();
                               }});
    }

    void TabService::Stop()
    {
        m_thread.Stop();
        std::lock_guard lock(m_pendingMutex);
        m_pending.clear();
    }

    const ITabSource* TabService::SourceFor(const WindowModel::WindowInfo& window) const
    {
        return MutableSourceFor(window);
    }

    ITabSource* TabService::MutableSourceFor(const WindowModel::WindowInfo& window) const
    {
        for (const auto& source : m_sources)
        {
            if (source->AppliesTo(window))
                return Disabled(source.get()) ? nullptr : source.get();
        }
        return nullptr;
    }

    void TabService::Read(const WindowModel::WindowInfo& window, bool justUsed)
    {
        ITabSource* source = MutableSourceFor(window);
        if (!source)
            return;
        {
            std::lock_guard lock(m_pendingMutex);
            if (!m_pending.insert(window.hwnd).second)
                return;
        }
        const HWND hwnd        = window.hwnd;
        const std::wstring app = window.exePath.empty() ? window.processName : window.exePath;
        const bool posted      = m_thread.Post(
            [this, source, hwnd, app, justUsed]
            {
                {
                    std::lock_guard lock(m_pendingMutex);
                    m_pending.erase(hwnd);
                }
                ReadNow(source, hwnd, app, justUsed);
            });
        if (!posted)
        {
            std::lock_guard lock(m_pendingMutex);
            m_pending.erase(hwnd);
        }
    }

    // Integrations thread.
    void TabService::ReadNow(ITabSource* source, HWND hwnd, const std::wstring& app, bool justUsed)
    {
        const auto now = Backoff::Clock::now();
        if (!m_backoff.Allowed(app, now))
            return;
        // Versions older than any we checked aren't read: their tab strip may differ.
        auto version = m_versions.find(app);
        if (version == m_versions.end())
            version = m_versions.emplace(app, ExeMajorVersion(app)).first;
        TabReadResult result;
        const int minimum = source->Info().minimumVersion;
        if (minimum > 0 && version->second > 0 && version->second < minimum)
        {
            result.status = TabReadStatus::Unsupported;
            result.error  = "needs version " + std::to_string(minimum);
            Note(source, TabSourceState::NeedsNewerVersion, result.error, version->second);
        }
        else
        {
            try
            {
                result = source->ReadTabs(hwnd, m_options.deadline);
            }
            catch (const std::exception& e)
            {
                Disable(source, std::string("threw: ") + e.what(), version->second);
                result = {TabReadStatus::Failed, {}, "threw"};
            }
            catch (...)
            {
                Disable(source, "threw", version->second);
                result = {TabReadStatus::Failed, {}, "threw"};
            }
            if (result.status == TabReadStatus::Ok)
            {
                if (const auto problem = Implausible(result.tabs); !problem.empty())
                {
                    Disable(source, problem, version->second);
                    result = {TabReadStatus::Failed, {}, problem};
                }
            }
            if (Disabled(source))
            {
                m_backoff.Succeeded(app); // nothing more to count: it's off until restart
            }
            else if (result.status == TabReadStatus::TimedOut || result.status == TabReadStatus::Failed)
            {
                Note(source, TabSourceState::Failed,
                     result.status == TabReadStatus::TimedOut ? std::string("timed out") : result.error,
                     version->second);
                if (m_backoff.Failed(app, now))
                {
                    ATP_LOG_WARN("Tabs: {} keeps failing ({}); leaving it alone for a while", Common::ToUtf8(app),
                                 result.error);
                    // A second pause means it isn't a passing hiccup.
                    if (++m_pauses[source] >= 2)
                        Disable(source, "kept timing out or failing", version->second);
                }
            }
            else
            {
                // A window without a tab strip (a browser's app window) isn't the source failing.
                if (result.status == TabReadStatus::Ok)
                    Note(source, TabSourceState::Working, {}, version->second);
                m_backoff.Succeeded(app);
            }
        }
        if (m_onRead)
            m_onRead(hwnd, std::move(result), justUsed);
    }

    std::string TabService::Implausible(const std::vector<TabInfo>& tabs)
    {
        if (tabs.size() > 2000)
            return "returned " + std::to_string(tabs.size()) + " tabs";
        std::set<std::wstring> ids;
        for (const auto& tab : tabs)
        {
            if (!ids.insert(tab.id).second)
                return "returned the same tab twice";
        }
        return {};
    }

    bool TabService::Disabled(const ITabSource* source) const
    {
        std::lock_guard lock(m_statusMutex);
        return m_disabled.count(source) != 0;
    }

    void TabService::Disable(const ITabSource* source, const std::string& why, int version)
    {
        {
            std::lock_guard lock(m_statusMutex);
            if (!m_disabled.insert(source).second)
                return;
        }
        ATP_LOG_WARN("Tabs: turned off {} (version {}) until AltTabPlus restarts: {}", source->Info().id, version, why);
        Note(source, TabSourceState::Disabled, why, version);
    }

    void TabService::Activate(const WindowModel::WindowInfo& window, std::wstring tabId)
    {
        ITabSource* source = MutableSourceFor(window);
        if (!source)
            return;
        m_thread.Post(
            [this, source, hwnd = window.hwnd, tabId = std::move(tabId)]
            {
                if (!source->Activate(hwnd, tabId, m_options.deadline))
                    ATP_LOG_INFO("Tabs: the tab to activate is gone; its window was activated instead");
            });
    }

    void TabService::Close(const WindowModel::WindowInfo& window, std::wstring tabId)
    {
        ITabSource* source = MutableSourceFor(window);
        if (!source)
            return;
        m_thread.Post(
            [this, source, hwnd = window.hwnd, tabId = std::move(tabId)]
            {
                if (!source->Close(hwnd, tabId, m_options.deadline))
                    ATP_LOG_INFO("Tabs: couldn't close a tab");
            });
    }

    void TabService::Flush()
    {
        std::promise<void> done;
        auto future = done.get_future();
        if (m_thread.Post([&done] { done.set_value(); }))
            future.wait();
    }

    // ---- FakeTabSource ---------------------------------------------------------------------

    TabReadResult FakeTabSource::ReadTabs(HWND window, std::chrono::milliseconds /*deadline*/)
    {
        if (delay.count() > 0)
            std::this_thread::sleep_for(delay);
        std::lock_guard lock(m_mutex);
        m_calls.push_back("read");
        if (throwOnRead)
            throw std::runtime_error("fake failure");
        TabReadResult result;
        result.status = m_status;
        if (m_status == TabReadStatus::Ok)
        {
            for (const auto& [hwnd, tabs] : m_tabs)
            {
                if (hwnd == window)
                    result.tabs = tabs;
            }
        }
        return result;
    }

    bool FakeTabSource::Activate(HWND /*window*/, const std::wstring& tabId, std::chrono::milliseconds /*deadline*/)
    {
        std::lock_guard lock(m_mutex);
        m_calls.push_back("activate " + Common::ToUtf8(tabId));
        return true;
    }

    bool FakeTabSource::Close(HWND /*window*/, const std::wstring& tabId, std::chrono::milliseconds /*deadline*/)
    {
        std::lock_guard lock(m_mutex);
        m_calls.push_back("close " + Common::ToUtf8(tabId));
        return true;
    }

    void FakeTabSource::SetTabs(HWND window, std::vector<TabInfo> tabs)
    {
        std::lock_guard lock(m_mutex);
        std::erase_if(m_tabs, [&](const auto& item) { return item.first == window; });
        m_tabs.emplace_back(window, std::move(tabs));
    }

    void FakeTabSource::SetResult(TabReadStatus status)
    {
        std::lock_guard lock(m_mutex);
        m_status = status;
    }

    std::vector<std::string> FakeTabSource::Calls()
    {
        std::lock_guard lock(m_mutex);
        return m_calls;
    }
}
