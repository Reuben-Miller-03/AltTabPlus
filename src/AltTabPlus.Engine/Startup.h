#pragma once

#include <filesystem>
#include <string>

namespace AltTabPlus::Engine
{
    // "Start with Windows": a value under the user's Run key pointing
    // at the exe, for the portable app and builds from source. The key can be changed for tests.
    class StartupRegistration
    {
    public:
        StartupRegistration() = default;
        StartupRegistration(std::wstring keyPath, std::wstring valueName);

        bool IsEnabled() const;
        // The exe it starts, or empty.
        std::filesystem::path Target() const;
        bool Enable(const std::filesystem::path& exe) const;
        bool Disable() const;

    private:
        std::wstring m_keyPath   = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
        std::wstring m_valueName = L"AltTabPlus";
    };

    // "Start with Windows" for this copy of the app: the scheduled task when it was installed
    // (Common/StartupTask.h, which also gives it administrator rights), else the Run key.
    bool StartsWithWindows();
    bool SetStartsWithWindows(bool on);
    // An installed copy starting: moves an older Run key entry into the task, so it doesn't
    // start twice, and makes the task if it's missing or starts another exe. Needs
    // administrator rights; does nothing otherwise.
    void RepairStartup();

    // This process's exe.
    std::filesystem::path CurrentExecutable();
}
