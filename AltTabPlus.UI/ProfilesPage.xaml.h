#pragma once

#include "ProfilesPage.g.h"

#include "AltTabPlus.Customization/Profiles.h"
#include "ListEntry.h"
#include "Loc.h"
#include "NewProfileDialog.xaml.h"
#include "ProfileDialog.xaml.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See ProfilesPage.idl and ProfilesPage.xaml.
    struct ProfilesPage : ProfilesPageT<ProfilesPage>
    {
        ProfilesPage() = default;

        void Attach(::AltTabPlus::UI::SettingsHost& host);
        // Reads profiles.json again and fills the page.
        void Refresh();

        void OnEdit(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDelete(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnNew(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnEditJson(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        fire_and_forget EditProfile(int index);
        fire_and_forget NewProfile();
        // Writes profiles.json and redraws the settings page (the Profile setting lists the names).
        bool Save(const ::AltTabPlus::Customization::ProfilesDocument& document);

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct ProfilesPage : ProfilesPageT<ProfilesPage, implementation::ProfilesPage>
    {
    };
}
