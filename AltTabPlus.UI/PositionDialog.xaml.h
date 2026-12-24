#pragma once

#include "PositionDialog.g.h"

#include <string>
#include <vector>

#include "AltTabPlus.Engine/WindowActions.h"
#include "Loc.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See PositionDialog.idl and PositionDialog.xaml.
    struct PositionDialog : PositionDialogT<PositionDialog>
    {
        PositionDialog() = default;

        // `taken`: the other positions' names, which this one can't have.
        void Load(const ::AltTabPlus::Engine::CustomPosition& position, std::vector<std::string> taken, bool isNew);
        ::AltTabPlus::Engine::CustomPosition Result();

        void OnNameChanged(Windows::Foundation::IInspectable const&,
                           Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
        void OnNumber(Microsoft::UI::Xaml::Controls::NumberBox const&,
                      Microsoft::UI::Xaml::Controls::NumberBoxValueChangedEventArgs const&);
        void OnDown(Windows::Foundation::IInspectable const&,
                    Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnMove(Windows::Foundation::IInspectable const&,
                    Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnUp(Windows::Foundation::IInspectable const&,
                  Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);

    private:
        void Show(); // the picture and the numbers
        void Check();

        ::AltTabPlus::Engine::CustomPosition m_position;
        std::vector<std::string> m_taken;
        Windows::Foundation::Point m_from{}; // where the drag started, 0 to 1
        bool m_drawing = false;
        bool m_showing = false; // the number boxes are being filled
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct PositionDialog : PositionDialogT<PositionDialog, implementation::PositionDialog>
    {
    };
}
