#include "Diagnostics.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Zip.h"

namespace AltTabPlus::Engine
{
    using Common::Localization::Format;
    using Common::Localization::Tr;
    using WindowModel::Eligibility;

    bool WindowDiagnosis::CanFixWithRule() const noexcept
    {
        return reason == ListingReason::ToolWindow || reason == ListingReason::NoActivate ||
               reason == ListingReason::OwnedByVisibleWindow || reason == ListingReason::Untitled;
    }

    WindowDiagnosis DiagnoseWindow(WindowModel::IWindowSystem& windows, HWND hwnd,
                                   const WindowModel::EligibilityOptions& options, const AppRules* rules,
                                   bool onOtherDesktop)
    {
        WindowDiagnosis d;
        d.hwnd              = hwnd;
        d.title             = windows.Title(hwnd);
        d.className         = windows.ClassName(hwnd);
        d.appUserModelId    = windows.AppUserModelId(hwnd);
        d.processId         = windows.ProcessId(hwnd);
        const auto info     = windows.QueryProcess(d.processId);
        d.processUnreadable = !info.valid;
        d.exePath           = info.exePath;
        if (d.appUserModelId.empty())
            d.appUserModelId = info.appUserModelId;
        const auto slash = d.exePath.find_last_of(L"\\/");
        d.processName    = slash == std::wstring::npos ? d.exePath : d.exePath.substr(slash + 1);

        WindowModel::WindowInfo window;
        window.hwnd           = hwnd;
        window.title          = d.title;
        window.className      = d.className;
        window.exePath        = d.exePath;
        window.processName    = d.processName;
        window.appUserModelId = d.appUserModelId;
        window.processId      = d.processId;

        const Eligibility eligibility = WindowModel::CheckEligibility(windows, hwnd, options);
        switch (eligibility)
        {
        case Eligibility::Eligible:    d.reason = ListingReason::Listed; break;
        case Eligibility::NotAWindow:  d.reason = ListingReason::NotAWindow; break;
        case Eligibility::ChildWindow: d.reason = ListingReason::ChildWindow; break;
        case Eligibility::NotVisible:  d.reason = ListingReason::NotVisible; break;
        case Eligibility::OwnProcess:  d.reason = ListingReason::OwnProcess; break;
        case Eligibility::ShellWindow: d.reason = ListingReason::ShellWindow; break;
        case Eligibility::Cloaked:
            d.reason = onOtherDesktop ? ListingReason::OtherDesktop : ListingReason::Cloaked;
            break;
        case Eligibility::ToolWindow:           d.reason = ListingReason::ToolWindow; break;
        case Eligibility::NoActivate:           d.reason = ListingReason::NoActivate; break;
        case Eligibility::OwnedByVisibleWindow: d.reason = ListingReason::OwnedByVisibleWindow; break;
        case Eligibility::Untitled:             d.reason = ListingReason::Untitled; break;
        }
        // The same order as the window tracker: "always show" admits what Windows' rules left out
        // for a soft reason, then "hide" removes whatever matches it.
        if (rules && d.CanFixWithRule())
        {
            if (const auto* rule = rules->AlwaysShowRule(window))
            {
                d.reason   = ListingReason::ListedByRule;
                d.ruleName = Common::ToUtf16(rule->name);
            }
        }
        if (rules && d.IsListed())
        {
            if (const auto* rule = rules->HidingRule(window))
            {
                d.reason   = ListingReason::HiddenByRule;
                d.ruleName = Common::ToUtf16(rule->name);
            }
        }
        return d;
    }

    std::wstring Explain(const WindowDiagnosis& d)
    {
        switch (d.reason)
        {
        case ListingReason::Listed: return Tr("diag.listed", L"It's in the switcher.");
        case ListingReason::ListedByRule:
            return Format(Tr("diag.listedByRule", L"It's in the switcher because the rule \"{0}\" always shows it."),
                          {d.ruleName});
        case ListingReason::NotAWindow: return Tr("diag.notAWindow", L"The window is gone.");
        case ListingReason::ChildWindow:
            return Tr("diag.child", L"It's part of another window, not a window of its own.");
        case ListingReason::NotVisible: return Tr("diag.hidden", L"It's hidden: the app isn't showing it right now.");
        case ListingReason::OwnProcess: return Tr("diag.own", L"It's one of AltTab+'s own windows.");
        case ListingReason::ShellWindow:
            return Tr("diag.shell", L"It's part of Windows itself (the desktop, the taskbar or a flyout).");
        case ListingReason::OtherDesktop:
            return Tr("diag.otherDesktop2", L"It's on another virtual desktop. Turn on \"Windows from all virtual "
                                            L"desktops\" (Settings > Switching) to list it.");
        case ListingReason::Cloaked:
            return Tr("diag.cloaked", L"Windows is keeping it out of sight (for example a suspended Store app).");
        case ListingReason::ToolWindow:
            return Tr("diag.tool", L"It's a tool window (a palette or floating toolbar), which Alt+Tab leaves out. "
                                   L"An \"always show\" rule lists it.");
        case ListingReason::NoActivate:
            return Tr("diag.noActivate", L"It asks never to be activated, so Alt+Tab leaves it out. An \"always "
                                         L"show\" rule lists it.");
        case ListingReason::OwnedByVisibleWindow:
            return Tr("diag.owned", L"It's a dialog or popup of a window that is listed; switching to that window "
                                    L"brings it up. An \"always show\" rule lists it on its own.");
        case ListingReason::Untitled:
            return Tr("diag.untitled", L"It has no title. Turn on \"Show windows without a title\", or add an "
                                       L"\"always show\" rule.");
        case ListingReason::HiddenByRule:
            return Format(Tr("diag.hiddenByRule", L"The rule \"{0}\" hides it."), {d.ruleName});
        }
        return {};
    }

    std::wstring DisplayLabel(const WindowDiagnosis& d)
    {
        if (!d.title.empty())
            return d.title;
        if (!d.processName.empty())
            return d.processName;
        return d.className;
    }

    Customization::AppRule AlwaysShowRuleFor(const WindowDiagnosis& d)
    {
        Customization::AppRule rule;
        const std::wstring who = d.processName.empty() ? d.className : d.processName;
        rule.name =
            Common::ToUtf8(Common::Localization::Format(Common::Tr("diag.alwaysShowNamed", L"Always show {0}"), {who}));
        if (!d.processName.empty())
            rule.match.process = Common::ToUtf8(d.processName);
        rule.match.windowClass = Common::ToUtf8(d.className);
        rule.alwaysShow        = true;
        return rule;
    }

    std::string_view ToString(ListingReason reason) noexcept
    {
        switch (reason)
        {
        case ListingReason::Listed:               return "listed";
        case ListingReason::ListedByRule:         return "listedByRule";
        case ListingReason::NotAWindow:           return "notAWindow";
        case ListingReason::ChildWindow:          return "childWindow";
        case ListingReason::NotVisible:           return "notVisible";
        case ListingReason::OwnProcess:           return "ownProcess";
        case ListingReason::ShellWindow:          return "shellWindow";
        case ListingReason::OtherDesktop:         return "otherDesktop";
        case ListingReason::Cloaked:              return "cloaked";
        case ListingReason::ToolWindow:           return "toolWindow";
        case ListingReason::NoActivate:           return "noActivate";
        case ListingReason::OwnedByVisibleWindow: return "ownedByVisibleWindow";
        case ListingReason::Untitled:             return "untitled";
        case ListingReason::HiddenByRule:         return "hiddenByRule";
        }
        return "unknown";
    }

    // ---- Report ------------------------------------------------------------------------------

    std::wstring HashTitle(const std::wstring& title)
    {
        std::uint32_t hash = 2166136261u; // FNV-1a
        for (wchar_t c : title)
        {
            hash ^= static_cast<std::uint32_t>(c);
            hash *= 16777619u;
        }
        wchar_t text[20];
        std::swprintf(text, 20, L"title-%08x", hash);
        return text;
    }

    std::string RedactTitles(std::string text, const std::vector<std::wstring>& titles)
    {
        std::vector<std::wstring> sorted = titles;
        // Longest first, so a title that contains a shorter one is replaced whole.
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
        for (const auto& title : sorted)
        {
            const std::string needle = Common::ToUtf8(title);
            if (needle.size() < 3)
                continue;
            const std::string replacement = Common::ToUtf8(HashTitle(title));
            for (std::size_t at = text.find(needle); at != std::string::npos;
                 at             = text.find(needle, at + replacement.size()))
            {
                text.replace(at, needle.size(), replacement);
            }
        }
        return text;
    }

    Settings::Json DiagnosesToJson(const std::vector<WindowDiagnosis>& windows, bool includeTitles)
    {
        Settings::Json list = Settings::Json::array();
        for (const auto& d : windows)
        {
            list.push_back({{"title", Common::ToUtf8(includeTitles ? d.title : HashTitle(d.title))},
                            {"class", Common::ToUtf8(d.className)},
                            {"process", Common::ToUtf8(d.processName)},
                            {"processUnreadable", d.processUnreadable},
                            {"reason", std::string(ToString(d.reason))},
                            {"rule", Common::ToUtf8(d.ruleName)}});
        }
        return list;
    }

    std::vector<ReportFile> PlanReport(const std::filesystem::path& settingsFolder,
                                       const std::filesystem::path& localFolder, const Settings::Json& diagnostics,
                                       const ReportOptions& options)
    {
        std::vector<ReportFile> files;
        std::error_code ignored;
        for (const auto& entry : std::filesystem::directory_iterator(localFolder / L"logs", ignored))
        {
            if (entry.is_regular_file(ignored) && entry.path().extension() == L".log")
                files.push_back({"logs/" + Common::ToUtf8(entry.path().filename().wstring()), entry.path(), {}});
        }
        for (const wchar_t* name : {L"settings.json", L"rules.json", L"profiles.json"})
        {
            if (std::filesystem::exists(settingsFolder / name, ignored))
                files.push_back({Common::ToUtf8(name), settingsFolder / name, {}});
        }
        if (std::filesystem::exists(localFolder / L"location.json", ignored))
            files.push_back({"location.json", localFolder / L"location.json", {}});
        files.push_back({"diagnostics.json", {}, diagnostics.dump(2)});
        if (options.includeCrashDump)
        {
            std::filesystem::path newest;
            std::filesystem::file_time_type newestTime{};
            for (const auto& entry : std::filesystem::directory_iterator(localFolder / L"crashes", ignored))
            {
                if (entry.path().extension() == L".dmp" && entry.last_write_time(ignored) > newestTime)
                {
                    newest     = entry.path();
                    newestTime = entry.last_write_time(ignored);
                }
            }
            if (!newest.empty())
                files.push_back({"crashes/" + Common::ToUtf8(newest.filename().wstring()), newest, {}});
        }
        return files;
    }

    bool WriteReport(const std::filesystem::path& destination, const std::vector<ReportFile>& files,
                     const ReportOptions& options, const std::vector<std::wstring>& titles, std::string* error)
    {
        std::vector<Common::ZipEntry> entries;
        for (const auto& file : files)
        {
            std::string data = file.content;
            if (!file.source.empty())
            {
                std::ifstream in(file.source, std::ios::binary);
                if (!in)
                    continue; // e.g. a log rotated away meanwhile
                data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            const bool text = file.source.extension() != L".dmp";
            if (text && !options.includeTitles)
                data = RedactTitles(std::move(data), titles);
            entries.push_back({file.nameInZip, std::vector<std::uint8_t>(data.begin(), data.end())});
        }
        return Common::WriteZip(destination, entries, error);
    }
}
