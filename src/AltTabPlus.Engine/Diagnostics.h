#pragma once

#include <Windows.h>

#include <filesystem>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Rules.h"
#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.WindowModel/Eligibility.h"
#include "AltTabPlus.WindowModel/WindowSystem.h"
#include "AppRules.h"

namespace AltTabPlus::Engine
{
    // Why a window is or isn't in the switcher:
    // Windows' rules (CheckEligibility) plus ours (desktops, per-app rules).
    enum class ListingReason
    {
        Listed,
        ListedByRule, // left out by Windows' rules, but a rule says "always show"
        NotAWindow,
        ChildWindow,
        NotVisible,
        OwnProcess,
        ShellWindow,
        OtherDesktop, // cloaked because it's on another virtual desktop
        Cloaked,      // cloaked for another reason (a suspended Store app, …)
        ToolWindow,
        NoActivate,
        OwnedByVisibleWindow,
        Untitled,
        HiddenByRule,
    };

    struct WindowDiagnosis
    {
        HWND hwnd = nullptr;
        std::wstring title;
        std::wstring className;
        std::wstring exePath; // empty when it couldn't be read (an elevated or protected process)
        std::wstring processName;
        std::wstring appUserModelId;
        DWORD processId        = 0;
        bool processUnreadable = false; // the process couldn't be opened at all
        ListingReason reason   = ListingReason::Listed;
        std::wstring ruleName; // HiddenByRule / ListedByRule: which rule
        // An "always show" rule would list it (the fix the page offers).
        bool CanFixWithRule() const noexcept;
        bool IsListed() const noexcept
        {
            return reason == ListingReason::Listed || reason == ListingReason::ListedByRule;
        }
    };

    // `onOtherDesktop` tells a cloaked window on another virtual desktop apart from other cloaked
    // windows (the caller asks IVirtualDesktopManager). Pure apart from `windows`.
    WindowDiagnosis DiagnoseWindow(WindowModel::IWindowSystem& windows, HWND hwnd,
                                   const WindowModel::EligibilityOptions& options, const AppRules* rules,
                                   bool onOtherDesktop);

    // One sentence for the user (translated), saying why and what to do.
    std::wstring Explain(const WindowDiagnosis& diagnosis);
    // The name a window goes by on the page when its title is empty: its process, else its class.
    std::wstring DisplayLabel(const WindowDiagnosis& diagnosis);

    // The "always show" rule that lists this window: its process (or class, when the process is
    // unreadable) and its window class.
    Customization::AppRule AlwaysShowRuleFor(const WindowDiagnosis& diagnosis);

    // ---- Diagnostic report ---------------------------------------------

    // A short stable stand-in for a title ("title-3f2a9c1e") when titles aren't included.
    std::wstring HashTitle(const std::wstring& title);
    // Every occurrence of each title (3 characters or longer) replaced by its hash.
    std::string RedactTitles(std::string text, const std::vector<std::wstring>& titles);

    struct ReportFile
    {
        std::string nameInZip;
        std::filesystem::path source; // empty for generated content
        std::string content;          // generated content (diagnostics.json)
    };

    struct ReportOptions
    {
        bool includeTitles    = false;
        bool includeCrashDump = false;
    };

    // What the report will contain, for the preview: the log(s), settings.json, rules.json,
    // profiles.json, location.json, diagnostics.json and, if asked, the newest crash dump.
    // `settingsFolder` is AppDataFolder(), `localFolder` LocalDataFolder().
    std::vector<ReportFile> PlanReport(const std::filesystem::path& settingsFolder,
                                       const std::filesystem::path& localFolder, const Settings::Json& diagnostics,
                                       const ReportOptions& options);

    // Writes the zip. Unless titles are included, every text file has `titles` redacted.
    bool WriteReport(const std::filesystem::path& destination, const std::vector<ReportFile>& files,
                     const ReportOptions& options, const std::vector<std::wstring>& titles,
                     std::string* error = nullptr);

    // Window entries for diagnostics.json: titles as hashes unless `includeTitles`.
    Settings::Json DiagnosesToJson(const std::vector<WindowDiagnosis>& windows, bool includeTitles);
    std::string_view ToString(ListingReason reason) noexcept;
}
