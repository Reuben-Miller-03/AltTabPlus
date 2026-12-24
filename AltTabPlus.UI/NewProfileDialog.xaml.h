#pragma once

#include "NewProfileDialog.g.h"

#include "Loc.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See NewProfileDialog.idl and NewProfileDialog.xaml.
    struct NewProfileDialog : NewProfileDialogT<NewProfileDialog>
    {
        NewProfileDialog() = default;

        hstring ProfileName() { return NameBox().Text(); }

        void OnNameChanged(Windows::Foundation::IInspectable const&,
                           Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&)
        {
            IsPrimaryButtonEnabled(!NameBox().Text().empty());
        }
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct NewProfileDialog : NewProfileDialogT<NewProfileDialog, implementation::NewProfileDialog>
    {
    };
}
