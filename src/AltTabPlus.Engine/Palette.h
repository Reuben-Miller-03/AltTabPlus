#pragma once

#include <Windows.h>

#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.WindowModel/Desktops.h"
#include "AltTabPlus.WindowModel/WindowInfo.h"

namespace AltTabPlus::Engine
{
    struct SwitcherEntry;

    // The command palette: the switcher's list shows things to do
    // instead of windows, searched the same way.
    enum class PaletteKind : std::uint8_t
    {
        Command, // run a command on the window that was current (close, minimise, …)
        Launch,  // start an app
        Desktop, // go to a virtual desktop
    };

    struct PaletteItem
    {
        PaletteKind kind = PaletteKind::Command;
        std::string command;   // Command: its id
        HWND window = nullptr; // Command: the window it acts on (null for commands that need none)
        std::wstring app;      // Launch: AppUserModelID or exe path (LaunchApp)
        int desktop = 0;       // Desktop: its number, 1-based in Task View order
    };

    // An app the palette can start, from the Start menu's list of apps.
    struct LaunchableApp
    {
        std::wstring name;
        std::wstring appKey; // AppUserModelID or exe path
    };

    // An action a connected plugin offers (Automation.h): a plugin.run: command.
    struct PaletteAction
    {
        std::string command;
        std::wstring name;
        std::wstring plugin;
    };

    struct PaletteInput
    {
        const Input::CommandRegistry* commands = nullptr;
        // The window commands act on (the one in front when the palette opened, or the one
        // selected when ">" was typed in the switcher). None: window commands aren't offered.
        std::optional<WindowModel::WindowInfo> target;
        std::vector<LaunchableApp> apps;
        std::vector<WindowModel::DesktopInfo> desktops;
        int currentDesktop = 0;             // 0 = unknown
        std::vector<PaletteAction> actions; // connected plugins' actions (needs `commands`)
    };

    // Window commands first, then desktops, then apps (alphabetical). Each entry's title is what
    // the search matches, and its display name says what kind of thing it is (shown as the app
    // name). Window commands carry the target's process details, so they show its icon.
    std::vector<SwitcherEntry> BuildPaletteEntries(const PaletteInput& input);

    // The commands the palette offers for a window, in order.
    const std::vector<std::string_view>& PaletteWindowCommands();
}
