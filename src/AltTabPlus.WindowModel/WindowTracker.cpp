#include "WindowTracker.h"

#include <algorithm>
#include <optional>
#include <unordered_set>

namespace AltTabPlus::WindowModel
{
    namespace
    {
        std::wstring FileName(const std::wstring& path)
        {
            const auto slash = path.find_last_of(L"\\/");
            return slash == std::wstring::npos ? path : path.substr(slash + 1);
        }

        bool Covers(const RECT& window, const RECT& monitor) noexcept
        {
            return window.left <= monitor.left && window.top <= monitor.top && window.right >= monitor.right &&
                   window.bottom >= monitor.bottom;
        }

        bool SameEntry(const WindowInfo& a, const WindowInfo& b)
        {
            return a.appWindow == b.appWindow && a.title == b.title && a.processId == b.processId &&
                   a.exePath == b.exePath && a.appUserModelId == b.appUserModelId && a.monitor == b.monitor &&
                   a.state == b.state && a.cloakFlags == b.cloakFlags && a.elevated == b.elevated &&
                   a.fullscreen == b.fullscreen && a.topmost == b.topmost;
        }
    }

    WindowTracker::WindowTracker(IWindowSystem& system, Options options)
        : m_system(system), m_options(std::move(options))
    {
    }

    void WindowTracker::Rescan()
    {
        bool changed = !m_seeded;

        // Drop windows that are gone or no longer qualify.
        std::vector<HWND> tracked;
        tracked.reserve(m_entries.size());
        for (const auto& [hwnd, info] : m_entries)
        {
            tracked.push_back(hwnd);
        }
        for (HWND hwnd : tracked)
        {
            if (!Qualifies(hwnd))
            {
                changed |= Remove(hwnd);
            }
        }

        // Add new ones in z-order (topmost first), refresh the rest.
        for (HWND hwnd : m_system.TopLevelWindows())
        {
            if (!Qualifies(hwnd))
            {
                continue;
            }
            auto found = m_entries.find(hwnd);
            if (found == m_entries.end())
            {
                m_entries.emplace(hwnd, Build(hwnd));
                m_mru.AddBack(hwnd);
                changed = true;
            }
            else
            {
                changed |= Refresh(found->second);
            }
        }

        if (!m_seeded)
        {
            m_seeded = true;
            if (HWND foreground = ResolveTracked(m_system.Foreground()))
            {
                Activate(foreground);
            }
        }
        ForgetUnusedProcesses();
        if (changed)
        {
            Changed();
        }
    }

    void WindowTracker::OnEvent(WindowEvent event, HWND hwnd)
    {
        bool changed = false;
        switch (event)
        {
        case WindowEvent::Foreground:
        {
            changed            = Evaluate(hwnd);
            const HWND entry   = ResolveTracked(hwnd);
            const bool atFront = !m_mru.Order().empty() && m_mru.Order().front() == entry;
            if (entry && !atFront)
            {
                Activate(entry);
                changed = true;
            }
            break;
        }
        case WindowEvent::Shown:
        case WindowEvent::Hidden:
        case WindowEvent::CloakChanged:
        {
            changed = Evaluate(hwnd);
            // Owned windows only qualify while their owner is hidden, so re-check them too.
            std::vector<HWND> owned;
            for (const auto& [entry, info] : m_entries)
            {
                if (entry != hwnd && m_system.Owner(entry) == hwnd)
                {
                    owned.push_back(entry);
                }
            }
            for (HWND entry : owned)
            {
                changed |= Evaluate(entry);
            }
            break;
        }
        case WindowEvent::Destroyed:
        {
            std::optional<WindowInfo> closed;
            if (const auto found = m_entries.find(hwnd); found != m_entries.end())
                closed = found->second;
            changed            = Remove(hwnd);
            const auto removed = std::find_if(m_recentlyRemoved.begin(), m_recentlyRemoved.end(),
                                              [hwnd](const WindowInfo& info) { return info.hwnd == hwnd; });
            if (removed != m_recentlyRemoved.end())
            {
                closed = closed ? closed : *removed;
                m_recentlyRemoved.erase(removed);
            }
            if (closed && m_onClosed)
                m_onClosed(*closed);
            if (changed)
            {
                ForgetUnusedProcesses();
            }
            break;
        }
        case WindowEvent::TitleChanged:
            // May also turn an untitled (untracked) window into an entry.
            changed = Evaluate(hwnd);
            break;
        case WindowEvent::StateChanged:
        case WindowEvent::MinimizeStart:
            // Very frequent (every move/resize); only look at windows we already track.
            if (auto found = m_entries.find(hwnd); found != m_entries.end())
            {
                changed = Refresh(found->second);
            }
            break;
        }
        if (changed)
        {
            Changed();
        }
    }

    std::vector<WindowInfo> WindowTracker::Snapshot()
    {
        std::vector<WindowInfo> result;
        result.reserve(m_mru.Size());
        for (HWND hwnd : m_mru.Order())
        {
            auto found = m_entries.find(hwnd);
            if (found == m_entries.end())
            {
                continue;
            }
            // Titles, states and positions aren't followed by events (too noisy while idle), so
            // read them now, when they're about to be shown.
            if (Refresh(found->second))
            {
                ++m_version;
            }
            WindowInfo info = found->second;
            info.hung       = m_system.IsHung(info.hwnd);
            if (m_options.hide && m_options.hide(info))
            {
                continue;
            }
            result.push_back(std::move(info));
        }
        return result;
    }

    void WindowTracker::RefreshAll()
    {
        bool changed = false;
        for (auto& [hwnd, info] : m_entries)
        {
            changed |= Refresh(info);
        }
        if (changed)
        {
            Changed();
        }
    }

    const WindowInfo* WindowTracker::Find(HWND hwnd) const
    {
        auto found = m_entries.find(hwnd);
        return found == m_entries.end() ? nullptr : &found->second;
    }

    // Eligible, or left out by Windows' rules for a reason "always show" may override.
    bool WindowTracker::Qualifies(HWND hwnd)
    {
        const Eligibility eligibility = CheckEligibility(m_system, hwnd, m_options.eligibility);
        if (eligibility == Eligibility::Eligible)
            return true;
        if (!m_options.alwaysShow)
            return false;
        const bool soft = eligibility == Eligibility::ToolWindow || eligibility == Eligibility::NoActivate ||
                          eligibility == Eligibility::OwnedByVisibleWindow || eligibility == Eligibility::Untitled;
        return soft && m_options.alwaysShow(Build(hwnd));
    }

    void WindowTracker::RulesChanged()
    {
        Rescan(); // windows only "always show" admits aren't tracked yet
        Changed();
    }

    void WindowTracker::SetEligibility(EligibilityOptions eligibility)
    {
        eligibility.ownProcessId = m_options.eligibility.ownProcessId;
        if (eligibility == m_options.eligibility)
        {
            return;
        }
        m_options.eligibility = eligibility;
        Rescan();
    }

    bool WindowTracker::Evaluate(HWND hwnd)
    {
        if (Qualifies(hwnd))
        {
            auto found = m_entries.find(hwnd);
            if (found == m_entries.end())
            {
                m_entries.emplace(hwnd, Build(hwnd));
                m_mru.AddBehindFront(hwnd);
                return true;
            }
            return Refresh(found->second);
        }
        return Remove(hwnd);
    }

    WindowInfo WindowTracker::Build(HWND hwnd)
    {
        WindowInfo info;
        info.hwnd      = hwnd;
        info.className = m_system.ClassName(hwnd);
        info.uwp       = info.className == WindowClasses::AppFrame;
        Refresh(info);
        return info;
    }

    bool WindowTracker::Refresh(WindowInfo& info)
    {
        const WindowInfo before = info;

        // A UWP frame hosts the app's CoreWindow only while the app is running and not
        // minimised; otherwise fall back to the frame (owned by ApplicationFrameHost).
        HWND appWindow = info.hwnd;
        if (info.uwp)
        {
            if (HWND core = m_system.FindChild(info.hwnd, WindowClasses::CoreWindow))
            {
                appWindow = core;
            }
        }
        info.appWindow = appWindow;

        const DWORD processId = m_system.ProcessId(appWindow);
        if (processId != info.processId || info.exePath.empty())
        {
            const ProcessInfo& process = Process(processId);
            info.processId             = processId;
            info.exePath               = process.exePath;
            info.processName           = FileName(process.exePath);
            info.elevated              = process.elevated;
            info.appUserModelId        = m_system.AppUserModelId(info.hwnd);
            if (info.appUserModelId.empty())
            {
                info.appUserModelId = process.appUserModelId;
            }
        }

        info.title      = m_system.Title(info.hwnd);
        info.cloakFlags = m_system.CloakFlags(info.hwnd);
        info.monitor    = m_system.Monitor(info.hwnd);
        if (m_system.IsMinimized(info.hwnd))
        {
            info.state = WindowState::Minimized;
        }
        else if (m_system.IsMaximized(info.hwnd))
        {
            info.state = WindowState::Maximized;
        }
        else
        {
            info.state = WindowState::Normal;
        }
        // Maximised windows can cover the whole monitor too (e.g. with an auto-hiding taskbar),
        // but they aren't fullscreen; real fullscreen windows (F11, borderless games) aren't maximised.
        // Bounds are kept up to date but don't count as a change: windows move constantly, and
        // their shape only matters the next time the switcher opens.
        info.bounds  = m_system.Bounds(info.hwnd);
        info.topmost = (m_system.ExStyle(info.hwnd) & WS_EX_TOPMOST) != 0;
        info.fullscreen =
            info.state == WindowState::Normal && Covers(info.bounds, m_system.MonitorBounds(info.monitor));

        return !SameEntry(before, info);
    }

    bool WindowTracker::Remove(HWND hwnd)
    {
        const auto found = m_entries.find(hwnd);
        if (found == m_entries.end())
        {
            return false;
        }
        constexpr std::size_t kRemembered = 16;
        std::erase_if(m_recentlyRemoved, [hwnd](const WindowInfo& info) { return info.hwnd == hwnd; });
        m_recentlyRemoved.push_back(found->second);
        if (m_recentlyRemoved.size() > kRemembered)
            m_recentlyRemoved.erase(m_recentlyRemoved.begin());
        m_entries.erase(found);
        m_mru.Remove(hwnd);
        return true;
    }

    void WindowTracker::Activate(HWND hwnd)
    {
        m_mru.Touch(hwnd);
        auto& entry         = m_entries[hwnd];
        entry.lastActivated = ++m_activationCount;
        entry.activatedAt   = std::chrono::steady_clock::now();
    }

    HWND WindowTracker::ResolveTracked(HWND hwnd)
    {
        // Focus may land on a dialog; credit the entry that owns it.
        for (int depth = 0; hwnd && depth < 16; ++depth)
        {
            if (m_entries.count(hwnd))
            {
                return hwnd;
            }
            hwnd = m_system.Owner(hwnd);
        }
        return nullptr;
    }

    const ProcessInfo& WindowTracker::Process(DWORD processId)
    {
        auto found = m_processes.find(processId);
        if (found == m_processes.end())
        {
            found = m_processes.emplace(processId, m_system.QueryProcess(processId)).first;
        }
        return found->second;
    }

    void WindowTracker::ForgetUnusedProcesses()
    {
        std::unordered_set<DWORD> inUse;
        for (const auto& [hwnd, info] : m_entries)
        {
            inUse.insert(info.processId);
        }
        for (auto it = m_processes.begin(); it != m_processes.end();)
        {
            it = inUse.count(it->first) ? std::next(it) : m_processes.erase(it);
        }
    }

    void WindowTracker::Changed()
    {
        ++m_version;
        if (m_onChanged)
        {
            m_onChanged();
        }
    }
}
