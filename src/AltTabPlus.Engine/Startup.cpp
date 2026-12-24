#include "Startup.h"

#include <Windows.h>

#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StartupTask.h"

#pragma comment(lib, "advapi32.lib")

namespace AltTabPlus::Engine
{
    StartupRegistration::StartupRegistration(std::wstring keyPath, std::wstring valueName)
        : m_keyPath(std::move(keyPath)), m_valueName(std::move(valueName))
    {
    }

    std::filesystem::path StartupRegistration::Target() const
    {
        wchar_t buffer[MAX_PATH * 2] = {};
        DWORD size                   = sizeof(buffer);
        if (RegGetValueW(HKEY_CURRENT_USER, m_keyPath.c_str(), m_valueName.c_str(), RRF_RT_REG_SZ, nullptr, buffer,
                         &size) != ERROR_SUCCESS)
        {
            return {};
        }
        std::wstring command(buffer);
        // Stored quoted: "C:\path\AltTabPlus.exe"
        if (command.size() >= 2 && command.front() == L'"')
        {
            const auto close = command.find(L'"', 1);
            command          = command.substr(1, close == std::wstring::npos ? std::wstring::npos : close - 1);
        }
        return command;
    }

    bool StartupRegistration::IsEnabled() const
    {
        return !Target().empty();
    }

    bool StartupRegistration::Enable(const std::filesystem::path& exe) const
    {
        const std::wstring command = L"\"" + exe.wstring() + L"\"";
        return RegSetKeyValueW(HKEY_CURRENT_USER, m_keyPath.c_str(), m_valueName.c_str(), REG_SZ, command.c_str(),
                               static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }

    bool StartupRegistration::Disable() const
    {
        const LSTATUS status = RegDeleteKeyValueW(HKEY_CURRENT_USER, m_keyPath.c_str(), m_valueName.c_str());
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }

    namespace
    {
        bool Installed()
        {
            return Common::InstallKindOf(CurrentExecutable().parent_path()) == Common::InstallKind::Installed;
        }
    }

    bool StartsWithWindows()
    {
        return Installed() ? Common::StartupTask().StartsAtSignIn() : StartupRegistration().IsEnabled();
    }

    bool SetStartsWithWindows(bool on)
    {
        if (Installed())
        {
            const Common::StartupTask task;
            return task.Exists() ? task.SetAtSignIn(on) : task.Register(CurrentExecutable(), on);
        }
        const StartupRegistration registration;
        return on ? registration.Enable(CurrentExecutable()) : registration.Disable();
    }

    void RepairStartup()
    {
        if (!Installed() || !Common::IsElevated())
            return;
        const Common::StartupTask task;
        const StartupRegistration runKey;
        const bool hadRunKey = runKey.IsEnabled();
        std::error_code error;
        const auto target = task.Target();
        if (!target || !std::filesystem::equivalent(*target, CurrentExecutable(), error))
        {
            const bool atSignIn = target ? task.StartsAtSignIn() : hadRunKey;
            ATP_LOG_INFO("Scheduled task {}", task.Register(CurrentExecutable(), atSignIn) ? "made" : "not made");
        }
        else if (hadRunKey && !task.StartsAtSignIn())
        {
            task.SetAtSignIn(true);
        }
        if (hadRunKey)
            runKey.Disable();
    }

    std::filesystem::path CurrentExecutable()
    {
        wchar_t path[MAX_PATH * 2] = {};
        GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        return path;
    }
}
