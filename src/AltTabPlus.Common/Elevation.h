#pragma once

#include <Windows.h>

#include <filesystem>
#include <string>

namespace AltTabPlus::Common
{
    // How this copy of the app got here, told by a marker file next to the exe: setup writes
    // "installed", the portable zip has "portable", and a build from source has neither.
    enum class InstallKind
    {
        Loose,
        Portable,
        Installed,
    };
    InstallKind InstallKindOf(const std::filesystem::path& exeFolder);

    // What this process's rights allow.
    enum class Rights
    {
        Elevated,   // runs as administrator
        CanElevate, // an administrator's account, running without the administrator rights
        Standard,   // an account without administrator rights (or UAC is off for it)
    };
    Rights CurrentRights();
    inline bool IsElevated()
    {
        return CurrentRights() == Rights::Elevated;
    }

    // Whether another process runs as administrator. False if it can't be asked, except when
    // access is denied: a normal process may not look into an elevated one, so that means yes.
    bool IsProcessElevated(DWORD pid);

    // Starts `file` as administrator (Windows asks the user). False if they said no.
    bool RunElevated(const std::filesystem::path& file, const std::wstring& arguments);

    // Opens an app, file, folder or link with the signed-in user's normal rights. When this
    // process is elevated, Explorer is asked to do it (Microsoft's ExecInExplorer sample), so
    // nothing the user opens inherits administrator rights; if Explorer isn't running, nothing
    // is opened. That may wait for Explorer, so then it runs on its own short-lived thread and
    // true only means it was asked. Any thread.
    bool OpenAsUser(const std::wstring& target, const std::wstring& arguments = {});
}
