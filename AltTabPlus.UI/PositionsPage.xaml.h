#pragma once

#include "PositionsPage.g.h"

#include <string>
#include <vector>

#include "Loc.h"
#include "PositionDialog.xaml.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See PositionsPage.idl and PositionsPage.xaml.
    struct PositionsPage : PositionsPageT<PositionsPage>
    {
        PositionsPage() = default;

        // Edits the setting windows.positions.
        void Attach(::AltTabPlus::UI::SettingsHost& host);
        // The setting may have changed.
        void Refresh();

        void OnAdd(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        fire_and_forget Edit(int index); // -1 = a new one
        void Remove(int index);

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
        std::vector<std::string> m_shown;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct PositionsPage : PositionsPageT<PositionsPage, implementation::PositionsPage>
    {
    };
}
