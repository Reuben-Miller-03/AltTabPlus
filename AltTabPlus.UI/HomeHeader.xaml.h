#pragma once

#include "HomeHeader.g.h"

#include "Loc.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See HomeHeader.idl and HomeHeader.xaml.
    struct HomeHeader : HomeHeaderT<HomeHeader>
    {
        HomeHeader() = default;

        void Attach(::AltTabPlus::UI::SettingsHost& host);
        void OnTry(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct HomeHeader : HomeHeaderT<HomeHeader, implementation::HomeHeader>
    {
    };
}
