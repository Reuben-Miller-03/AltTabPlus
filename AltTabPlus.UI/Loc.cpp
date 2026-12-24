#include "pch.h"

#include "Loc.h"
#if __has_include("Loc.g.cpp")
#include "Loc.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"

namespace winrt::AltTabPlus_UI::implementation
{
    Windows::Foundation::IInspectable Loc::ProvideValue()
    {
        return box_value(hstring(::AltTabPlus::Common::Tr(::AltTabPlus::Common::ToUtf8(m_id), m_text)));
    }
}
