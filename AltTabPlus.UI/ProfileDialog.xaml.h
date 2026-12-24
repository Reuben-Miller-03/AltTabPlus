#pragma once

#include "ProfileDialog.g.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "AltTabPlus.Customization/Profiles.h"
#include "Loc.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See ProfileDialog.idl and ProfileDialog.xaml.
    struct ProfileDialog : ProfileDialogT<ProfileDialog>
    {
        ProfileDialog() = default;

        // Fills the form. `registry` names the settings and checks their values; it must outlive
        // the dialog.
        void Load(const ::AltTabPlus::Customization::Profile& profile,
                  const ::AltTabPlus::Settings::SettingsRegistry& registry);
        // The profile as saved (valid once the dialog closed with Save).
        const ::AltTabPlus::Customization::Profile& Result() const noexcept { return m_result; }

        void OnSave(Microsoft::UI::Xaml::Controls::ContentDialog const&,
                    Microsoft::UI::Xaml::Controls::ContentDialogButtonClickEventArgs const& args);

    private:
        // The form as a profile, or nullopt with `error` set when a field doesn't fit.
        std::optional<::AltTabPlus::Customization::Profile> Read(std::wstring& error);

        const ::AltTabPlus::Settings::SettingsRegistry* m_registry = nullptr;
        ::AltTabPlus::Customization::Profile m_profile;                              // what the form started from
        ::AltTabPlus::Customization::Profile m_result;                               // what Save produced
        std::vector<std::pair<std::string, ::AltTabPlus::Settings::Json>> m_changes; // dotted key → value
        std::vector<Microsoft::UI::Xaml::Controls::CheckBox> m_keep;                 // one per m_changes entry
        std::vector<std::string> m_keys;                                             // AddKeyBox's items
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct ProfileDialog : ProfileDialogT<ProfileDialog, implementation::ProfileDialog>
    {
    };
}
