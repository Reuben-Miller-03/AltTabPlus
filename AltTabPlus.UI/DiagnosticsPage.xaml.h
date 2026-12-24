#pragma once

#include "DiagnosticsPage.g.h"

#include <functional>
#include <vector>

#include "AltTabPlus.Engine/Diagnostics.h"
#include "ListEntry.h"
#include "Loc.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See DiagnosticsPage.idl and DiagnosticsPage.xaml.
    struct DiagnosticsPage : DiagnosticsPageT<DiagnosticsPage>
    {
        DiagnosticsPage() = default;

        // `appDiagnostics` is the app's own part (version, profile, first-frame timings).
        void Attach(::AltTabPlus::UI::SettingsHost& host, std::function<::AltTabPlus::Settings::Json()> appDiagnostics);
        // Reads the engine's state again and fills the page.
        void Refresh();

        void OnStateLoaded(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCheck(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAlwaysShow(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnReportOptions(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExport(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        ::AltTabPlus::Settings::Json Collect(bool includeTitles) const;
        void FillReportPreview();

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
        std::function<::AltTabPlus::Settings::Json()> m_appDiagnostics;
        std::vector<::AltTabPlus::Engine::WindowDiagnosis> m_diagnoses; // the last check, windows left out first
        bool m_reportTitles = false;
        bool m_reportDump   = false;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct DiagnosticsPage : DiagnosticsPageT<DiagnosticsPage, implementation::DiagnosticsPage>
    {
    };
}
