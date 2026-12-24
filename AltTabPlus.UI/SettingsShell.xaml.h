#pragma once

#include "SettingsShell.g.h"

// The card templates use these (the XAML type info includes this header to find them).
#include "Loc.h"
#include "SettingItem.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See SettingsShell.idl. Only the markup; AltTabPlus::UI::SettingsWindow fills and drives it.
    struct SettingsShell : SettingsShellT<SettingsShell>
    {
        SettingsShell() = default;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct SettingsShell : SettingsShellT<SettingsShell, implementation::SettingsShell>
    {
    };
}
