#pragma once

#include <Windows.h>

#include <string>
#include <string_view>

namespace AltTabPlus::Common
{
    // Where the automation API listens (Engine/AutomationServer.h):
    // \\.\pipe\AltTabPlus.Automation.<suffix>, with a manual-reset "ready" event
    // (Local\AltTabPlus.Automation.Ready.<suffix>) set while it listens. The suffix is the
    // session id, so each signed-in user's copy has its own. Here so clients (the CLI) needn't
    // link the engine.
    struct AutomationNames
    {
        std::wstring pipe;
        std::wstring ready;
    };

    inline AutomationNames MakeAutomationNames(std::wstring_view suffix)
    {
        return {L"\\\\.\\pipe\\AltTabPlus.Automation." + std::wstring(suffix),
                L"Local\\AltTabPlus.Automation.Ready." + std::wstring(suffix)};
    }

    inline AutomationNames DefaultAutomationNames()
    {
        DWORD session = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        return MakeAutomationNames(std::to_wstring(session));
    }
}
