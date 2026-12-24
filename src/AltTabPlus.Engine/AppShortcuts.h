#pragma once

#include <Windows.h>

#include <string_view>
#include <vector>

#include "AltTabPlus.WindowModel/WindowInfo.h"

namespace AltTabPlus::Engine
{
    // What a direct app shortcut ("app.focus:<app>") does now.
    struct AppFocusChoice
    {
        HWND window = nullptr; // activate this window
        bool launch = false;   // the app has no windows: start it
    };

    // `windows` in MRU order (foreground first). Not in front yet: its most recent window. Already
    // in front: its least recent window, so pressing again cycles through all of them. No
    // windows: launch. Apps match by AppKey, ignoring case (exe paths aren't case-sensitive).
    AppFocusChoice ChooseAppWindow(const std::vector<WindowModel::WindowInfo>& windows, std::wstring_view appKey);

    // Starts an app by exe path or AppUserModelID (through shell:AppsFolder). Doesn't wait.
    bool LaunchApp(std::wstring_view appKey);
}
