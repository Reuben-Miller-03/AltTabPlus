#include "ExtensionBridge.h"

#include <dwmapi.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"

#pragma comment(lib, "dwmapi.lib")

namespace AltTabPlus::Integrations
{
    namespace
    {
        bool SameFileName(const std::wstring& path, const std::wstring& name)
        {
            const std::wstring file = std::filesystem::path(path).filename().wstring();
            return file.size() == name.size() &&
                   std::equal(file.begin(), file.end(), name.begin(),
                              [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); });
        }

        std::wstring ProcessImage(DWORD pid)
        {
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process)
                return {};
            wchar_t path[MAX_PATH * 2]{};
            DWORD size    = static_cast<DWORD>(std::size(path));
            const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
            CloseHandle(process);
            return ok ? std::wstring(path, size) : std::wstring{};
        }

        std::wstring TabIdText(std::int64_t id)
        {
            return std::to_wstring(id);
        }
    }

    ExtensionBridge::ExtensionBridge(Options options) : m_options(std::move(options)) {}

    ExtensionBridge::~ExtensionBridge()
    {
        Stop();
    }

    bool ExtensionBridge::Start(ChangedCallback onChanged)
    {
        if (m_server.IsRunning())
            return true;
        m_onChanged = std::move(onChanged);
        Common::PipeServer::Options options;
        options.pipe       = m_options.names.pipe;
        options.ready      = m_options.names.ready;
        options.threadName = L"Extension";
        options.maxMessage = kMaxMessageFromBrowser;
        Common::PipeServer::Callbacks callbacks;
        callbacks.accept       = [this](std::uint64_t, DWORD pid) { return Accept(pid); };
        callbacks.message      = [this](std::uint64_t client, std::string message) { OnMessage(client, message); };
        callbacks.disconnected = [this](std::uint64_t client) { OnDisconnected(client); };
        if (!m_server.Start(std::move(options), std::move(callbacks)))
            return false;
        ATP_LOG_INFO("Extension: listening for browsers");
        return true;
    }

    void ExtensionBridge::Stop()
    {
        m_server.Stop();
        m_browsers.clear();
        std::lock_guard lock(m_mutex);
        m_windows.clear();
    }

    bool ExtensionBridge::Accept(DWORD pid) const
    {
        const std::wstring image = ProcessImage(pid);
        if (!image.empty() && SameFileName(image, m_options.hostExeName))
            return true;
        ATP_LOG_WARN("Extension: refused a connection from {}",
                     image.empty() ? "an unknown process" : Common::ToUtf8(image));
        return false;
    }

    std::vector<HWND> ExtensionBridge::Forget(std::uint64_t client)
    {
        std::vector<HWND> gone;
        for (auto it = m_windows.begin(); it != m_windows.end();)
        {
            if (it->second.client == client)
            {
                gone.push_back(it->first);
                it = m_windows.erase(it);
            }
            else
                ++it;
        }
        return gone;
    }

    void ExtensionBridge::OnMessage(std::uint64_t client, const std::string& text)
    {
        Browser& browser         = m_browsers[client];
        ExtensionMessage message = ParseExtensionMessage(text);
        switch (message.kind)
        {
        case ExtensionMessage::Kind::Invalid: ATP_LOG_DEBUG("Extension: ignored a message: {}", message.error); return;
        case ExtensionMessage::Kind::Hello:
            browser.pid    = message.browserPid;
            browser.exe    = message.browserExe;
            browser.editor = message.editor;
            ATP_LOG_INFO("Extension: {} ({}) connected", Common::ToUtf8(message.browserExe), message.browserPid);
            if (!browser.editor)
            {
                std::string options;
                {
                    std::lock_guard lock(m_mutex);
                    options = OptionsCommand(m_options.icons, m_options.addresses);
                }
                m_server.Send(client, options);
            }
            return;
        case ExtensionMessage::Kind::Icons:
            // The state that uses them follows; what's no longer used goes when there are too many.
            if (browser.icons.size() + message.icons.size() > kMaxIconsPerClient)
                browser.icons.clear();
            for (auto& [key, icon] : message.icons)
                browser.icons[key] = std::move(icon);
            return;
        case ExtensionMessage::Kind::State: break;
        }
        auto candidates = browser.pid ? TopLevelWindowsOf(browser.pid) : std::vector<WindowCandidate>{};
        if (browser.editor)
        {
            // Each of an editor's windows connects by itself, all from one process.
            std::erase_if(candidates,
                          [&](const WindowCandidate& c)
                          {
                              return std::any_of(m_browsers.begin(), m_browsers.end(),
                                                 [&](const auto& other)
                                                 {
                                                     return other.first != client &&
                                                            std::any_of(other.second.match.begin(),
                                                                        other.second.match.end(), [&](const auto& m)
                                                                        { return m.second == c.hwnd; });
                                                 });
                          });
        }
        auto match = MatchBrowserWindows(message.windows, candidates, browser.match);
        std::vector<HWND> changed;
        {
            std::lock_guard lock(m_mutex);
            changed = Forget(client);
            for (auto& window : message.windows)
            {
                const auto found = match.find(window.id);
                if (found == match.end())
                    continue;
                Entry entry{client, window.id, std::move(window.tabs), {}};
                for (const auto& tab : entry.tabs)
                {
                    const auto icon = tab.iconKey.empty() ? browser.icons.end() : browser.icons.find(tab.iconKey);
                    entry.icons.push_back(icon == browser.icons.end() ? nullptr : icon->second);
                }
                m_windows[found->second] = std::move(entry);
                changed.push_back(found->second);
            }
        }
        browser.match = std::move(match);
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        if (m_onChanged && !changed.empty())
            m_onChanged(std::move(changed));
    }

    void ExtensionBridge::OnDisconnected(std::uint64_t client)
    {
        m_browsers.erase(client);
        std::vector<HWND> changed;
        {
            std::lock_guard lock(m_mutex);
            changed = Forget(client);
        }
        ATP_LOG_INFO("Extension: a browser disconnected");
        if (m_onChanged && !changed.empty())
            m_onChanged(std::move(changed));
    }

    bool ExtensionBridge::Has(HWND window) const
    {
        std::lock_guard lock(m_mutex);
        return m_windows.count(window) != 0;
    }

    TabReadResult ExtensionBridge::Tabs(HWND window) const
    {
        std::lock_guard lock(m_mutex);
        const auto found = m_windows.find(window);
        if (found == m_windows.end())
            return {TabReadStatus::Unsupported, {}, "the extension didn't report this window"};
        TabReadResult result{TabReadStatus::Ok, {}, {}};
        const auto& entry = found->second;
        for (std::size_t i = 0; i < entry.tabs.size(); ++i)
        {
            const auto& tab = entry.tabs[i];
            result.tabs.push_back({TabIdText(tab.id), tab.title, tab.index, tab.active, entry.icons[i]});
        }
        return result;
    }

    std::vector<std::string> ExtensionBridge::Addresses(HWND window) const
    {
        std::vector<std::string> addresses;
        std::lock_guard lock(m_mutex);
        if (!m_options.addresses)
            return addresses;
        if (const auto found = m_windows.find(window); found != m_windows.end())
        {
            for (const auto& tab : found->second.tabs)
            {
                if (!tab.address.empty())
                    addresses.push_back(tab.address);
            }
        }
        return addresses;
    }

    void ExtensionBridge::SetOptions(bool icons, bool addresses)
    {
        std::vector<std::uint64_t> clients;
        {
            std::lock_guard lock(m_mutex);
            if (m_options.icons == icons && m_options.addresses == addresses)
                return;
            m_options.icons     = icons;
            m_options.addresses = addresses;
            for (auto& [window, entry] : m_windows)
            {
                if (std::find(clients.begin(), clients.end(), entry.client) == clients.end())
                    clients.push_back(entry.client);
                if (!addresses)
                {
                    for (auto& tab : entry.tabs)
                        tab.address.clear();
                }
            }
        }
        for (const auto client : clients)
            m_server.Send(client, OptionsCommand(icons, addresses));
    }

    bool ExtensionBridge::Lookup(HWND window, const std::wstring& tabId, Entry& entry, std::int64_t& tab) const
    {
        try
        {
            std::size_t used = 0;
            tab              = std::stoll(tabId, &used);
            if (used != tabId.size())
                return false;
        }
        catch (const std::exception&)
        {
            return false;
        }
        std::lock_guard lock(m_mutex);
        const auto found = m_windows.find(window);
        if (found == m_windows.end())
            return false;
        const auto& tabs = found->second.tabs;
        if (std::none_of(tabs.begin(), tabs.end(), [&](const BrowserTab& t) { return t.id == tab; }))
            return false;
        entry = {found->second.client, found->second.windowId, {}, {}};
        return true;
    }

    bool ExtensionBridge::Activate(HWND window, const std::wstring& tabId)
    {
        Entry entry;
        std::int64_t tab = 0;
        return Lookup(window, tabId, entry, tab) &&
               m_server.Send(entry.client, ActivateTabCommand(entry.windowId, tab));
    }

    bool ExtensionBridge::Close(HWND window, const std::wstring& tabId)
    {
        Entry entry;
        std::int64_t tab = 0;
        return Lookup(window, tabId, entry, tab) && m_server.Send(entry.client, CloseTabCommand(tab));
    }

    std::vector<WindowCandidate> TopLevelWindowsOf(DWORD pid)
    {
        struct Search
        {
            DWORD pid;
            std::vector<WindowCandidate> found;
        } search{pid, {}};
        EnumWindows(
            [](HWND hwnd, LPARAM param) -> BOOL
            {
                auto& search = *reinterpret_cast<Search*>(param);
                DWORD owner  = 0;
                GetWindowThreadProcessId(hwnd, &owner);
                if (owner != search.pid || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER))
                    return TRUE;
                // Another process's caption is read from the window manager without a message,
                // so a hung browser can't block this.
                wchar_t title[kMaxTitleLength + 1]{};
                const int length = GetWindowTextW(hwnd, title, static_cast<int>(std::size(title)));
                if (length <= 0)
                    return TRUE;
                WindowCandidate candidate;
                candidate.hwnd      = hwnd;
                candidate.title     = std::wstring(title, static_cast<std::size_t>(length));
                candidate.minimized = IsIconic(hwnd) != FALSE;
                if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &candidate.frame,
                                                 sizeof(candidate.frame))))
                    GetWindowRect(hwnd, &candidate.frame);
                const UINT dpi  = GetDpiForWindow(hwnd);
                candidate.scale = dpi ? dpi / 96.0 : 1.0;
                search.found.push_back(std::move(candidate));
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&search));
        return search.found;
    }

    TabSourceInfo ExtensionTabSourceInfo()
    {
        return {"extension",
                L"Browsers and VS Code with the AltTab+ extension",
                {L"msedge.exe", L"chrome.exe", L"brave.exe", L"vivaldi.exe", L"firefox.exe", L"code.exe",
                 L"code - insiders.exe", L"vscodium.exe", L"cursor.exe", L"windsurf.exe"},
                {},
                false};
    }

    ExtensionTabSource::ExtensionTabSource(std::shared_ptr<ExtensionBridge> bridge)
        : m_info(ExtensionTabSourceInfo()), m_bridge(std::move(bridge))
    {
    }

    bool ExtensionTabSource::AppliesTo(const WindowModel::WindowInfo& window) const
    {
        return m_bridge && m_bridge->Has(window.hwnd);
    }

    TabReadResult ExtensionTabSource::ReadTabs(HWND window, std::chrono::milliseconds)
    {
        return m_bridge ? m_bridge->Tabs(window) : TabReadResult{};
    }

    bool ExtensionTabSource::Activate(HWND window, const std::wstring& tabId, std::chrono::milliseconds)
    {
        return m_bridge && m_bridge->Activate(window, tabId);
    }

    bool ExtensionTabSource::Close(HWND window, const std::wstring& tabId, std::chrono::milliseconds)
    {
        return m_bridge && m_bridge->Close(window, tabId);
    }
}
