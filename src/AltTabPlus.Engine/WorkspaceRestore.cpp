#include "WorkspaceRestore.h"

#include <algorithm>
#include <utility>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Integrations/ExtensionProtocol.h"
#include "AltTabPlus.Integrations/Tabs.h"

namespace AltTabPlus::Engine
{
    namespace
    {
        bool SameApp(const Customization::WorkspaceWindow& saved, const WindowModel::WindowInfo& window)
        {
            const std::wstring app = Common::ToUtf16(saved.app);
            return !app.empty() && _wcsicmp(app.c_str(), window.IconKey().c_str()) == 0;
        }
    }

    Customization::Workspace CaptureWorkspace(
        std::string name, std::string displayName, const std::vector<WindowModel::WindowInfo>& windows,
        const std::function<bool(HWND, RECT&)>& normalFrame,
        const std::function<void(const WindowModel::WindowInfo&, Customization::WorkspaceWindow&)>& extend)
    {
        Customization::Workspace workspace;
        workspace.name        = std::move(name);
        workspace.displayName = std::move(displayName);
        for (const auto& window : windows)
        {
            if (window.IconKey().empty())
                continue; // nothing to start it again with
            RECT frame = window.bounds;
            if (!normalFrame || !normalFrame(window.hwnd, frame))
                frame = window.bounds;
            if (frame.right <= frame.left || frame.bottom <= frame.top)
                continue;
            Customization::WorkspaceWindow saved;
            saved.app    = Common::ToUtf8(window.IconKey());
            saved.title  = Common::ToUtf8(window.title);
            saved.x      = frame.left;
            saved.y      = frame.top;
            saved.width  = frame.right - frame.left;
            saved.height = frame.bottom - frame.top;
            saved.state  = window.state == WindowModel::WindowState::Maximized   ? "maximized"
                           : window.state == WindowModel::WindowState::Minimized ? "minimized"
                                                                                 : "normal";
            if (extend)
                extend(window, saved);
            workspace.windows.push_back(std::move(saved));
        }
        return workspace;
    }

    std::wstring TabArguments(const Customization::WorkspaceWindow& window)
    {
        const std::wstring exe = Integrations::ExeName(Common::ToUtf16(window.browser));
        const bool firefox     = exe == L"firefox.exe";
        const bool chromium =
            exe == L"msedge.exe" || exe == L"chrome.exe" || exe == L"brave.exe" || exe == L"vivaldi.exe";
        if (!firefox && !chromium)
            return {};
        std::wstring arguments;
        for (const auto& address : window.tabs)
        {
            if (!Integrations::IsWebAddress(address))
                continue;
            // Firefox: the first in a new window, the others as tabs of it.
            const std::wstring next =
                (firefox ? (arguments.empty() ? L"-new-window " : L" -new-tab ") : L" ") + Common::ToUtf16(address);
            if (arguments.size() + next.size() > 30000)
                break; // Windows' limit is 32767 with the exe's path
            arguments += next;
        }
        return arguments.empty() || firefox ? arguments : L"--new-window" + arguments;
    }

    RECT FrameOf(const Customization::WorkspaceWindow& window)
    {
        return {window.x, window.y, window.x + window.width, window.y + window.height};
    }

    WindowModel::WindowState StateOf(const Customization::WorkspaceWindow& window)
    {
        if (window.state == "maximized")
            return WindowModel::WindowState::Maximized;
        if (window.state == "minimized")
            return WindowModel::WindowState::Minimized;
        return WindowModel::WindowState::Normal;
    }

    RestorePlan PlanRestore(const Customization::Workspace& workspace,
                            const std::vector<WindowModel::WindowInfo>& windows)
    {
        RestorePlan plan;
        std::vector<bool> used(windows.size(), false);
        std::vector<std::optional<std::size_t>> taken(workspace.windows.size());
        // Same app and title first, so two documents of one app each go back to their place.
        for (std::size_t s = 0; s < workspace.windows.size(); ++s)
        {
            const auto& saved = workspace.windows[s];
            for (std::size_t w = 0; w < windows.size(); ++w)
            {
                if (!used[w] && SameApp(saved, windows[w]) && !saved.title.empty() &&
                    Common::ToUtf8(windows[w].title) == saved.title)
                {
                    used[w]  = true;
                    taken[s] = w;
                    break;
                }
            }
        }
        // Then any window of the app, most recent first.
        for (std::size_t s = 0; s < workspace.windows.size(); ++s)
        {
            if (taken[s])
                continue;
            for (std::size_t w = 0; w < windows.size(); ++w)
            {
                if (!used[w] && SameApp(workspace.windows[s], windows[w]))
                {
                    used[w]  = true;
                    taken[s] = w;
                    break;
                }
            }
        }
        for (std::size_t s = 0; s < workspace.windows.size(); ++s)
        {
            if (taken[s])
                plan.moves.push_back({s, windows[*taken[s]].hwnd});
            else
                plan.launches.push_back(s);
        }
        return plan;
    }

    PendingRestore::PendingRestore(Customization::Workspace workspace, std::vector<std::size_t> launches,
                                   const std::vector<WindowModel::WindowInfo>& windowsBefore,
                                   Clock::time_point deadline)
        : m_workspace(std::move(workspace)), m_waiting(std::move(launches)), m_deadline(deadline)
    {
        m_seen.reserve(windowsBefore.size());
        for (const auto& window : windowsBefore)
            m_seen.push_back(window.hwnd);
    }

    std::optional<std::size_t> PendingRestore::Claim(const WindowModel::WindowInfo& window)
    {
        if (std::find(m_seen.begin(), m_seen.end(), window.hwnd) != m_seen.end())
            return std::nullopt;
        for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it)
        {
            if (SameApp(m_workspace.windows[*it], window))
            {
                const std::size_t saved = *it;
                m_waiting.erase(it);
                m_seen.push_back(window.hwnd);
                return saved;
            }
        }
        return std::nullopt;
    }
}
