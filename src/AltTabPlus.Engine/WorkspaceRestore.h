#pragma once

#include <Windows.h>

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Workspaces.h"
#include "AltTabPlus.WindowModel/WindowInfo.h"

namespace AltTabPlus::Engine
{
    // Workspaces: saving the windows on screen and putting them back.
    // Pure logic; the engine does the Win32 part (placing, starting apps) on its thread.

    // The windows to save, in the order given (most recent first). `normalFrame` gives a window's
    // visible frame as it is when restored (maximised and minimised windows too); when it fails
    // the window's current bounds are used. `extend` may add to each saved window (its tabs).
    Customization::Workspace CaptureWorkspace(
        std::string name, std::string displayName, const std::vector<WindowModel::WindowInfo>& windows,
        const std::function<bool(HWND, RECT&)>& normalFrame,
        const std::function<void(const WindowModel::WindowInfo&, Customization::WorkspaceWindow&)>& extend = {});

    // The command line that opens a saved browser window's tabs in a window of their own, or empty
    // when `browser` isn't a browser we know or no address is a web address. Only http(s) addresses
    // without quotes or spaces get in (Integrations::IsWebAddress), as many as fit.
    std::wstring TabArguments(const Customization::WorkspaceWindow& window);

    RECT FrameOf(const Customization::WorkspaceWindow& window);
    WindowModel::WindowState StateOf(const Customization::WorkspaceWindow& window);

    // Which open window goes where, and which apps must be started. Each saved window takes an
    // open window of the same app (exe path or AppUserModelID), preferring the same title, else
    // the most recent; each open window is used once.
    struct RestorePlan
    {
        struct Move
        {
            std::size_t saved; // index in the workspace's windows
            HWND window;
        };
        std::vector<Move> moves;
        std::vector<std::size_t> launches; // saved windows with no open window: start their app
    };
    RestorePlan PlanRestore(const Customization::Workspace& workspace,
                            const std::vector<WindowModel::WindowInfo>& windows);

    // A restore waiting for the apps it started (event-driven: the engine calls Claim when the
    // window list changes, and Expired from a one-shot timer at the deadline). Engine thread.
    class PendingRestore
    {
    public:
        using Clock = std::chrono::steady_clock;
        PendingRestore(Customization::Workspace workspace, std::vector<std::size_t> launches,
                       const std::vector<WindowModel::WindowInfo>& windowsBefore, Clock::time_point deadline);

        // A window in the list now: the saved window it fills, if it's new and of an app still
        // being waited for. Windows already there when the restore began never count.
        std::optional<std::size_t> Claim(const WindowModel::WindowInfo& window);

        bool Done() const noexcept { return m_waiting.empty(); }
        Clock::time_point Deadline() const noexcept { return m_deadline; }
        const Customization::Workspace& Workspace() const noexcept { return m_workspace; }

    private:
        Customization::Workspace m_workspace;
        std::vector<std::size_t> m_waiting;
        std::vector<HWND> m_seen;
        Clock::time_point m_deadline;
    };
}
