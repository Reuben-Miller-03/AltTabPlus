#include "SampleData.h"

#include <chrono>
#include <string>

#include "AltTabPlus.Common/Localization.h"

namespace AltTabPlus::Engine
{
    using Common::Localization::Tr;

    namespace
    {
        SwitcherEntry Entry(int n, std::wstring title, std::wstring app, std::wstring exe)
        {
            SwitcherEntry entry;
            entry.window.hwnd          = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(n * 16));
            entry.window.title         = std::move(title);
            entry.window.processName   = exe;
            entry.window.exePath       = L"C:\\Program Files\\" + app + L"\\" + exe;
            entry.window.processId     = static_cast<DWORD>(1000 + n * 4);
            entry.window.className     = L"SampleWindow";
            entry.window.bounds        = RECT{0, 0, 1600, 900};
            entry.window.monitorNumber = 1;
            entry.window.desktopNumber = 1;
            entry.window.desktopName   = Tr("sample.desktop1", L"Desktop 1");
            entry.window.lastActivated = static_cast<std::uint64_t>(100 - n);
            // Activated a few minutes apart, most recent first.
            entry.window.activatedAt = SampleNow() - std::chrono::minutes(n * 7);
            entry.displayName        = std::move(app);
            return entry;
        }

        std::vector<SwitcherEntry> Typical()
        {
            return {
                Entry(1, Tr("preview.mail", L"Inbox - Mail"), L"Mail", L"olk.exe"),
                Entry(2, Tr("preview.report", L"Quarterly report.docx"), L"Word", L"WINWORD.EXE"),
                Entry(3, Tr("preview.code", L"main.cpp - Visual Studio"), L"Visual Studio", L"devenv.exe"),
                Entry(4, Tr("preview.photos", L"Holiday photos"), L"Photos", L"Photos.exe"),
                Entry(5, Tr("preview.terminal", L"PowerShell"), L"Terminal", L"WindowsTerminal.exe"),
                Entry(6, Tr("preview.music", L"Playlist"), L"Music", L"Music.exe"),
            };
        }

        std::vector<SwitcherEntry> Many(int count)
        {
            auto typical = Typical();
            std::vector<SwitcherEntry> entries;
            for (int i = 0; i < count; ++i)
            {
                auto entry        = typical[static_cast<std::size_t>(i) % typical.size()];
                entry.window.hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>((i + 1) * 16));
                if (i >= static_cast<int>(typical.size()))
                    entry.window.title += L" (" + std::to_wstring(i / typical.size() + 1) + L")";
                entries.push_back(std::move(entry));
            }
            return entries;
        }
    }

    const std::vector<SampleSet>& AllSampleSets()
    {
        static const std::vector<SampleSet> sets = {
            SampleSet::Typical,    SampleSet::One,    SampleSet::Eight,     SampleSet::Sixty,
            SampleSet::LongTitles, SampleSet::States, SampleSet::Elsewhere, SampleSet::Tabs,
        };
        return sets;
    }

    std::wstring SampleSetName(SampleSet set)
    {
        switch (set)
        {
        case SampleSet::One:        return Tr("sample.one", L"One window");
        case SampleSet::Eight:      return Tr("sample.eight", L"Eight windows");
        case SampleSet::Sixty:      return Tr("sample.sixty", L"Sixty windows");
        case SampleSet::LongTitles: return Tr("sample.long", L"Long titles");
        case SampleSet::States:     return Tr("sample.states", L"Minimised, hung, admin…");
        case SampleSet::Elsewhere:  return Tr("sample.elsewhere", L"Other monitors and desktops");
        case SampleSet::Tabs:       return Tr("sample.tabs", L"Browser tabs");
        case SampleSet::Typical:
        default:                    return Tr("sample.typical", L"Six windows");
        }
    }

    // When the sample windows were "opened": lastActivatedAgo counts from here.
    std::chrono::steady_clock::time_point SampleNow()
    {
        return std::chrono::steady_clock::time_point{} + std::chrono::hours(24);
    }

    std::vector<SwitcherEntry> SampleEntries(SampleSet set)
    {
        switch (set)
        {
        case SampleSet::One:   return {Typical()[1]};
        case SampleSet::Eight: return Many(8);
        case SampleSet::Sixty: return Many(60);
        case SampleSet::LongTitles:
        {
            auto entries = Typical();
            entries[0].window.title =
                Tr("sample.longMail", L"Re: Fwd: Re: Planning for the offsite next quarter (venues, travel, "
                                      L"agenda, budget and who brings the snacks) - Inbox - Mail");
            entries[1].window.title =
                L"C:\\Users\\someone\\Documents\\Projects\\2026\\Clients\\Northwind\\Reports\\Quarterly\\"
                L"Q3 revenue and forecast - final - reviewed (2).docx";
            entries[2].displayName = Tr("sample.longApp", L"Microsoft Visual Studio Enterprise 2026 Preview");
            return entries;
        }
        case SampleSet::States:
        {
            auto entries                 = Typical();
            entries[0].window.state      = WindowModel::WindowState::Minimized;
            entries[1].window.state      = WindowModel::WindowState::Maximized;
            entries[2].window.hung       = true;
            entries[3].window.elevated   = true;
            entries[4].pinned            = true;
            entries[5].window.fullscreen = true;
            return entries;
        }
        case SampleSet::Elsewhere:
        {
            auto entries = Typical();
            for (std::size_t i = 0; i < entries.size(); ++i)
            {
                auto& w          = entries[i].window;
                w.monitorNumber  = static_cast<int>(i % 2) + 1;
                w.monitorName    = i % 2 ? L"DELL U2720Q" : L"Built-in display";
                w.desktopNumber  = static_cast<int>(i % 3) + 1;
                w.desktopName    = Common::Localization::Format(Tr("sample.desktopN", L"Desktop {0}"),
                                                                {std::to_wstring(w.desktopNumber)});
                w.onOtherDesktop = w.desktopNumber != 1;
            }
            return entries;
        }
        case SampleSet::Tabs:
        {
            std::vector<SwitcherEntry> entries;
            const std::wstring tabs[] = {Tr("sample.tab1", L"News - Microsoft Start"),
                                         Tr("sample.tab2", L"Pull request #482 - GitHub"),
                                         Tr("sample.tab3", L"Weather forecast"), Tr("sample.tab4", L"Recipes")};
            for (int i = 0; i < 4; ++i)
            {
                auto entry        = Entry(i + 1, tabs[i], L"Microsoft Edge", L"msedge.exe");
                entry.kind        = EntryKind::Tab;
                entry.tabId       = std::to_wstring(i + 1);
                entry.windowTitle = Tr("sample.browser", L"Microsoft Edge");
                entries.push_back(std::move(entry));
            }
            auto mail        = Typical()[0];
            mail.window.hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(100 * 16));
            entries.push_back(std::move(mail));
            return entries;
        }
        case SampleSet::Typical:
        default:                 return Typical();
        }
    }
}
