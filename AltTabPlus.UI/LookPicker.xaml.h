#pragma once

#include "LookPicker.g.h"

#include <string>
#include <vector>

#include "AltTabPlus.Customization/Catalog.h"
#include "Loc.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See LookPicker.idl and LookPicker.xaml.
    struct LookPicker : LookPickerT<LookPicker>
    {
        LookPicker() = default;

        // `kind` is Theme or Layout; `rows` how many rows show before "Show all".
        void Attach(::AltTabPlus::UI::SettingsHost& host, ::AltTabPlus::Customization::CatalogKind kind, int rows);
        // The setting may have changed: marks the tile in use, and draws the pictures again when
        // the look they show has (the layouts are drawn in the current theme and the other way
        // round).
        void Refresh();

        void OnSelectionChanged(Windows::Foundation::IInspectable const&,
                                Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnSizeChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::SizeChangedEventArgs const&);
        void OnShowAll(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        struct Tile
        {
            std::string name;
            Microsoft::UI::Xaml::Controls::GridViewItem item{nullptr};
            Microsoft::UI::Xaml::Controls::Border picture{nullptr};
            bool drawn = false; // in the look in use now
        };
        bool IsTheme() const noexcept { return m_kind == ::AltTabPlus::Customization::CatalogKind::Theme; }
        const char* Key() const noexcept { return IsTheme() ? "appearance.theme" : "appearance.layout"; }
        void Arrange();             // which tiles show
        void DrawNext(int drawing); // one picture at a time, only of tiles that show

        ::AltTabPlus::UI::SettingsHost* m_host          = nullptr;
        ::AltTabPlus::Customization::CatalogKind m_kind = ::AltTabPlus::Customization::CatalogKind::Theme;
        std::vector<Tile> m_tiles;
        std::string m_look; // what the pictures were drawn with
        int m_drawing  = 0; // a newer drawing replaces one still going
        int m_rows     = 2;
        int m_columns  = 0;
        bool m_all     = false;
        bool m_filling = false; // selecting a tile from here isn't the user's choice
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct LookPicker : LookPickerT<LookPicker, implementation::LookPicker>
    {
    };
}
