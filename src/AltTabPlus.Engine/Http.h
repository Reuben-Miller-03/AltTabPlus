#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::Engine
{
    // One HTTPS GET through WinHTTP (the update check and the gallery). Blocking, with 5-second
    // connect/send/receive timeouts per step: call it off the UI and engine threads. Never sends
    // anything but the request line and the headers given; WinHTTP's default redirect policy
    // never follows HTTPS to HTTP.
    struct HttpResponse
    {
        unsigned long status = 0; // 0 when there was no answer (offline, DNS, TLS)
        std::vector<std::uint8_t> body;
        bool tooBig = false; // stopped at maxBytes
        bool Ok() const noexcept { return status == 200 && !tooBig; }
    };

    HttpResponse HttpsGet(std::wstring_view host, std::wstring_view path, std::uint64_t maxBytes,
                          std::wstring_view headers = {});
}
