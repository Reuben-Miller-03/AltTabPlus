#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace AltTabPlus::Common
{
    // The installed app's scheduled task (Task Scheduler 2.0): how it runs as administrator
    // without asking each time. It starts the exe with the highest rights the user has, when
    // they sign in (if `atSignIn`) and whenever Run is called, which is how the Start menu
    // shortcut gets an elevated copy. One task per user, since each has their own settings.
    //
    // Register, SetAtSignIn and Remove need administrator rights; the rest work without.
    // Calls block for the Task Scheduler service (milliseconds) and set up COM themselves; not
    // for the engine or input thread. No logging: setup uses this file too.
    class StartupTask
    {
    public:
        // `user` is DOMAIN\name; empty for the user signed in to this session (not the
        // administrator whose password was typed for setup, who may be someone else).
        explicit StartupTask(std::wstring user = {});

        const std::wstring& Name() const noexcept { return m_name; }
        const std::wstring& User() const noexcept { return m_user; }

        bool Register(const std::filesystem::path& exe, bool atSignIn) const;
        bool Exists() const { return Target().has_value(); }
        std::optional<std::filesystem::path> Target() const; // the exe it starts
        bool StartsAtSignIn() const;
        bool SetAtSignIn(bool on) const;
        bool Run(const std::wstring& arguments = {}) const;
        bool Remove() const;

        // Every AltTabPlus task on the PC, whoever it's for (uninstall).
        static bool RemoveAll();

        // The user signed in to this session, as DOMAIN\name.
        static std::wstring SessionUser();

    private:
        std::wstring m_user;
        std::wstring m_name;
    };
}
