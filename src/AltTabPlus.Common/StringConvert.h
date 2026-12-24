#pragma once

#include <string>
#include <string_view>

namespace AltTabPlus::Common
{
    // UTF-16 (Win32 "W" APIs) -> UTF-8 (logging, JSON, settings).
    // Invalid UTF-16 (e.g. unpaired surrogates) becomes U+FFFD rather than failing.
    std::string ToUtf8(std::wstring_view text);

    // UTF-8 -> UTF-16. Invalid UTF-8 sequences become U+FFFD rather than failing.
    std::wstring ToUtf16(std::string_view text);
}
