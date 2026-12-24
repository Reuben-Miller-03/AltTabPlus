#pragma once

#include "BackupPage.g.h"

#include "ListEntry.h"
#include "Loc.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See BackupPage.idl and BackupPage.xaml. File work happens on the UI thread except package
    // install/export (PackageDialogs.h), as before the move to XAML.
    struct BackupPage : BackupPageT<BackupPage>
    {
        BackupPage() = default;

        // Before the page is shown; fills it from the settings folder.
        void Attach(::AltTabPlus::UI::SettingsHost& host);
        // Shows one part: "backup" or "share".
        void ShowOnly(std::wstring_view part);
        // Reads the folder, the export names and the installed packages again.
        void Refresh();

        void OnChangeFolder(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDefaultFolder(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnBackUp(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRestore(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnImport(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExportKindChanged(Windows::Foundation::IInspectable const&,
                                 Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnExport(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnInstallPackage(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSaveAsPackage(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        fire_and_forget OnUninstall(Windows::Foundation::IInspectable const& sender,
                                    Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        void MoveFolder(const std::filesystem::path& folder);
        void FillExportNames();

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct BackupPage : BackupPageT<BackupPage, implementation::BackupPage>
    {
    };
}
