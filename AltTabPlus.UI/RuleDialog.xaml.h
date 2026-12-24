#pragma once

#include "RuleDialog.g.h"

#include "AltTabPlus.Customization/Rules.h"
#include "Loc.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See RuleDialog.idl and RuleDialog.xaml.
    struct RuleDialog : RuleDialogT<RuleDialog>
    {
        RuleDialog() = default;

        // Fills the form; `isNew` picks the title.
        void Load(const ::AltTabPlus::Customization::AppRule& rule, bool isNew);
        // The rule as the form now says.
        ::AltTabPlus::Customization::AppRule Read();

        void OnSave(Microsoft::UI::Xaml::Controls::ContentDialog const&,
                    Microsoft::UI::Xaml::Controls::ContentDialogButtonClickEventArgs const& args);

    private:
        ::AltTabPlus::Customization::AppRule m_rule; // what the form started from (keeps fields it doesn't show)
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct RuleDialog : RuleDialogT<RuleDialog, implementation::RuleDialog>
    {
    };
}
