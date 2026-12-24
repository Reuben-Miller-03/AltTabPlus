#include "pch.h"

#include "DiagnosticsPage.xaml.h"
#if __has_include("DiagnosticsPage.g.cpp")
#include "DiagnosticsPage.g.cpp"
#endif

#include <future>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/AppRules.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "FileDialogs.h"
#include "SettingsFiles.h"
#include "SettingsUi.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using Windows::Foundation::IInspectable;
namespace EngineNs = ::AltTabPlus::Engine;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Json = ::AltTabPlus::Settings::Json;

namespace winrt::AltTabPlus_UI::implementation
{
    void DiagnosticsPage::Attach(::AltTabPlus::UI::SettingsHost& host, std::function<Json()> appDiagnostics)
    {
        m_host           = &host;
        m_appDiagnostics = std::move(appDiagnostics);
        Refresh();
    }

    Json DiagnosticsPage::Collect(bool includeTitles) const
    {
        auto* engine = m_host->SwitcherEngine();
        Json json    = engine ? engine->DiagnosticsJson() : Json::object();
        if (m_appDiagnostics)
            json["app"] = m_appDiagnostics();
        json["windows"] = EngineNs::DiagnosesToJson(m_diagnoses, includeTitles);
        return json;
    }

    void DiagnosticsPage::Refresh()
    {
        const auto yes = [](bool value) { return value ? Tr("diag.yes", L"Yes") : Tr("diag.no", L"No"); };
        auto status    = ::AltTabPlus::UI::NewEntryList();
        const auto row = [&](const std::wstring& title, const std::wstring& detail)
        { status.Append(::AltTabPlus::UI::MakeListEntry({.title = title, .detail = detail})); };
        // Several lines of a list, one per line.
        const auto lines = [](const Json& list)
        {
            std::wstring text;
            for (const auto& line : list)
            {
                if (line.is_string())
                    text += (text.empty() ? L"" : L"\n") + ToUtf16(line.get<std::string>());
            }
            return text;
        };

        std::wstring attention; // the first thing that is wrong
        const Json state = Collect(true);
        if (const auto input = state.find("input"); input != state.end())
        {
            if (!input->value("hookInstalled", false) || input->value("paused", false))
                attention = input->value("paused", false)
                                ? Tr("diag.paused", L"AltTab+ is paused: Windows' own Alt+Tab is used")
                                : Tr("diag.notWorking", L"AltTab+ can't see the keyboard. Restart it.");
            row(Tr("diag.hook", L"Keyboard"),
                Format(
                    Tr("diag.hookDetail", L"Sees Alt+Tab: {0}. Paused: {1}. Reconnected {2} time(s) since the start."),
                    {yes(input->value("hookInstalled", false)), yes(input->value("paused", false)),
                     std::to_wstring(input->value("hookReinstalls", 0))}));
            row(Tr("diag.mouseHook", L"Hot corner, screen edge and mouse button"),
                yes(input->value("mouseHookInstalled", false)));
        }
        if (const auto keymap = state.find("keymap"); keymap != state.end())
        {
            const auto problems = lines(keymap->value("problems", Json::array()));
            if (attention.empty() && !problems.empty())
                attention = Tr("diag.shortcutProblem", L"Some shortcuts can't be used");
            row(Format(Tr("diag.keymap", L"Shortcuts: {0}"), {ToUtf16(keymap->value("name", std::string()))}),
                problems.empty() ? Tr("diag.noProblems", L"No problems") : problems);
        }
        if (const auto appearance = state.find("appearance"); appearance != state.end())
        {
            const auto issues = lines(appearance->value("issues", Json::array()));
            if (attention.empty() && !issues.empty())
                attention = Tr("diag.lookProblem", L"The theme or layout has a problem");
            row(Format(Tr("diag.appearance", L"Layout {0}, theme {1}"),
                       {ToUtf16(appearance->value("layout", std::string())),
                        ToUtf16(appearance->value("theme", std::string()))}),
                issues.empty() ? Tr("diag.noProblems2", L"No problems") : issues);
        }
        if (const auto app = state.find("app"); app != state.end())
        {
            const auto profile = app->value("profile", std::string());
            row(Tr("diag.profile", L"Active profile"), profile.empty() ? Tr("diag.none", L"None") : ToUtf16(profile));
            std::wstring frames;
            for (const auto& frame : app->value("firstFrames", Json::array()))
            {
                frames += (frames.empty() ? L"" : L"\n") + Format(Tr("diag.frame", L"{0}: {1} ms with {2} windows"),
                                                                  {ToUtf16(frame.value("layout", std::string())),
                                                                   std::to_wstring(frame.value("ms", 0.0)).substr(0, 5),
                                                                   std::to_wstring(frame.value("windows", 0))});
            }
            row(Tr("diag.frames", L"Time to show (last openings)"),
                frames.empty() ? Tr("diag.noFrames", L"The switcher hasn't opened yet") : frames);
        }
        std::wstring monitors;
        for (const auto& monitor : state.value("monitors", Json::array()))
        {
            const auto bounds = monitor.value("bounds", Json::array());
            monitors += (monitors.empty() ? L"" : L"\n") +
                        Format(Tr("diag.monitor", L"Monitor {0}: {1}×{2} at {3} dpi"),
                               {std::to_wstring(monitor.value("number", 0)),
                                std::to_wstring(bounds.size() == 4 ? bounds[2].get<int>() - bounds[0].get<int>() : 0),
                                std::to_wstring(bounds.size() == 4 ? bounds[3].get<int>() - bounds[1].get<int>() : 0),
                                std::to_wstring(monitor.value("dpi", 96))}) +
                        (monitor.value("primary", false) ? Tr("diag.primary", L" (main)") : L"");
        }
        row(Tr("diag.monitors", L"Monitors"), monitors);
        std::wstring desktops;
        for (const auto& desktop : state.value("desktops", Json::array()))
        {
            desktops += (desktops.empty() ? L"" : L"\n") + ToUtf16(desktop.value("name", std::string())) +
                        (desktop.value("current", false) ? Tr("diag.current", L" (current)") : L"");
        }
        row(Tr("diag.desktops", L"Virtual desktops"),
            desktops.empty() ? Tr("diag.noDesktops", L"Not available on this version of Windows") : desktops);
        StatusList().ItemsSource(status);
        const std::wstring stateTitle  = attention.empty() ? Tr("diag.working", L"Everything is working")
                                                           : Tr("diag.attention", L"Something needs attention");
        const std::wstring stateDetail = attention.empty() ? Tr("diag.details", L"Open for the details") : attention;
        StateTitle().Text(stateTitle);
        StateDetail().Text(stateDetail);
        ::AltTabPlus::UI::NameExpanderHeader(StateExpander(), stateTitle, stateDetail);

        // ---- Why isn't my window listed?
        CheckButton().Content(box_value(m_diagnoses.empty() ? Tr("diag.check", L"Check every window")
                                                            : Tr("diag.checkAgain", L"Check again")));
        auto windows = ::AltTabPlus::UI::NewEntryList();
        for (std::size_t i = 0; i < m_diagnoses.size(); ++i)
        {
            const auto& diagnosis = m_diagnoses[i];
            std::wstring detail   = EngineNs::Explain(diagnosis);
            if (diagnosis.processUnreadable)
                detail += L" " + Tr("diag.unreadable", L"(Its program couldn't be read: it runs as administrator or "
                                                       L"is protected.)");
            const std::wstring who   = diagnosis.processName.empty() ? diagnosis.className : diagnosis.processName;
            const std::wstring title = EngineNs::DisplayLabel(diagnosis) + L"  ·  " + who;
            const bool fixable       = diagnosis.CanFixWithRule();
            windows.Append(::AltTabPlus::UI::MakeListEntry(
                {.id         = std::to_wstring(i),
                 .title      = title,
                 .detail     = detail,
                 .action     = fixable ? Tr("diag.alwaysShow", L"Always show it") : L"",
                 .actionName = fixable ? Format(Tr("diag.alwaysShowNamed", L"Always show {0}"), {title}) : L""}));
        }
        WindowList().ItemsSource(windows);

        // ---- Report
        TitlesBox().IsChecked(m_reportTitles);
        DumpBox().IsChecked(m_reportDump);
        FillReportPreview();
    }

    void DiagnosticsPage::FillReportPreview()
    {
        std::wstring preview;
        for (const auto& file : EngineNs::PlanReport(EngineNs::AppDataFolder(), EngineNs::LocalDataFolder(), {},
                                                     {m_reportTitles, m_reportDump}))
            preview += (preview.empty() ? L"" : L", ") + ::AltTabPlus::Common::ToUtf16(file.nameInZip);
        ContainsCard().Description(hstring(preview));
    }

    // Its header can be named only once it's drawn; a later Refresh names it again.
    void DiagnosticsPage::OnStateLoaded(IInspectable const&, RoutedEventArgs const&)
    {
        ::AltTabPlus::UI::NameExpanderHeader(StateExpander(), std::wstring(StateTitle().Text()),
                                             std::wstring(StateDetail().Text()));
    }

    void DiagnosticsPage::OnCheck(IInspectable const&, RoutedEventArgs const&)
    {
        auto* engine = m_host->SwitcherEngine();
        if (!engine)
            return;
        auto future = engine->DiagnoseWindows();
        if (future.wait_for(std::chrono::seconds(3)) == std::future_status::ready)
        {
            m_diagnoses = future.get();
            std::stable_sort(m_diagnoses.begin(), m_diagnoses.end(),
                             [](const auto& a, const auto& b) { return !a.IsListed() && b.IsListed(); });
        }
        Refresh();
    }

    void DiagnosticsPage::OnAlwaysShow(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto entry = sender.as<FrameworkElement>().DataContext().try_as<AltTabPlus_UI::ListEntry>();
        if (!entry)
            return;
        const auto index = static_cast<std::size_t>(std::stoul(std::wstring(entry.Id())));
        if (index >= m_diagnoses.size())
            return;
        auto document = ::AltTabPlus::UI::LoadRulesFile();
        document.rules.push_back(EngineNs::AlwaysShowRuleFor(m_diagnoses[index]));
        std::string error;
        if (!::AltTabPlus::UI::SaveRulesFile(document, &error))
        {
            m_host->Notify(false, Tr("settings3.rulesJsonCouldnTBe", L"The rules couldn't be saved"), ToUtf16(error));
            return;
        }
        m_host->Notify(
            true, Tr("diag.ruleAdded", L"Rule added"),
            Tr("diag.ruleAddedDetail", L"The window will be in the switcher. Edit the rule under Apps & games."));
    }

    void DiagnosticsPage::OnReportOptions(IInspectable const&, RoutedEventArgs const&)
    {
        m_reportTitles = TitlesBox().IsChecked().Value();
        m_reportDump   = DumpBox().IsChecked().Value();
        FillReportPreview();
    }

    void DiagnosticsPage::OnExport(IInspectable const&, RoutedEventArgs const&)
    {
        const EngineNs::ReportOptions options{m_reportTitles, m_reportDump};
        const auto plan = EngineNs::PlanReport(EngineNs::AppDataFolder(), EngineNs::LocalDataFolder(),
                                               Collect(options.includeTitles), options);
        std::wstring list;
        for (const auto& file : plan)
            list += ToUtf16(file.nameInZip) + L"\n";
        const auto path =
            ::AltTabPlus::UI::PickSaveFile(m_host->Hwnd(), Tr("diag.saveReport", L"Save the diagnostic report"),
                                           {{Tr("diag.zip", L"Zip file"), L"*.zip"}}, L"AltTabPlus-diagnostics.zip");
        if (!path)
            return;
        std::vector<std::wstring> titles;
        for (const auto& diagnosis : m_diagnoses)
            titles.push_back(diagnosis.title);
        if (auto* engine = m_host->SwitcherEngine())
        {
            for (const auto& entry : engine->Latest()->entries)
                titles.push_back(entry.window.title);
        }
        std::string error;
        if (EngineNs::WriteReport(*path, plan, options, titles, &error))
            m_host->Notify(true, Tr("diag.saved", L"Diagnostic report saved"), list);
        else
            m_host->Notify(false, Tr("diag.notSaved", L"The report couldn't be saved"), ToUtf16(error));
    }
}
