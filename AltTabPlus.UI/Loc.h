#pragma once

#include "Loc.g.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See Loc.idl. UI thread (made by the XAML parser).
    struct Loc : LocT<Loc>
    {
        Loc() = default;

        hstring Id() const { return m_id; }
        void Id(hstring const& value) { m_id = value; }
        hstring Text() const { return m_text; }
        void Text(hstring const& value) { m_text = value; }

        Windows::Foundation::IInspectable ProvideValue();
        Windows::Foundation::IInspectable ProvideValue(Microsoft::UI::Xaml::IXamlServiceProvider const&)
        {
            return ProvideValue();
        }

    private:
        hstring m_id;
        hstring m_text;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct Loc : LocT<Loc, implementation::Loc>
    {
    };
}
