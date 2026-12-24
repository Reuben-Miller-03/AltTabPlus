#include "AppShortcuts.h"

#include <string>

#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "OverlayModel.h"

namespace AltTabPlus::Engine
{
    namespace
    {
        bool SameApp(std::wstring_view a, std::wstring_view b)
        {
            return a.size() == b.size() && CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
                                                                static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
        }
    }

    AppFocusChoice ChooseAppWindow(const std::vector<WindowModel::WindowInfo>& windows, std::wstring_view appKey)
    {
        AppFocusChoice choice;
        const WindowModel::WindowInfo* newest = nullptr;
        const WindowModel::WindowInfo* oldest = nullptr;
        for (const auto& window : windows)
        {
            if (!SameApp(AppKey(window), appKey))
                continue;
            if (!newest)
                newest = &window;
            oldest = &window;
        }
        if (!newest)
        {
            choice.launch = true;
            return choice;
        }
        const bool inFront = &windows.front() == newest;
        choice.window      = inFront ? oldest->hwnd : newest->hwnd;
        return choice;
    }

    bool LaunchApp(std::wstring_view appKey)
    {
        // Exe paths start with a drive or a share. Anything else is an id in the Apps folder
        // (an AppUserModelID, or "{known folder}\app.exe" for some desktop apps).
        const bool isPath   = (appKey.size() > 2 && appKey[1] == L':') || appKey.starts_with(L"\\\\");
        std::wstring target = isPath ? std::wstring(appKey) : L"shell:AppsFolder\\" + std::wstring(appKey);
        const bool ok       = Common::OpenAsUser(target); // never with our administrator rights
        if (ok)
            ATP_LOG_INFO("Started {}", Common::ToUtf8(target));
        return ok;
    }
}
