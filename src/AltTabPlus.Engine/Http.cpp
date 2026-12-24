#include "Http.h"

#include <Windows.h>
#include <winhttp.h>

#include <algorithm>

#pragma comment(lib, "winhttp.lib")

namespace AltTabPlus::Engine
{
    HttpResponse HttpsGet(std::wstring_view host, std::wstring_view path, std::uint64_t maxBytes,
                          std::wstring_view headers)
    {
        HttpResponse response;
        const std::wstring hostText(host), pathText(path), headerText(headers);
        HINTERNET session = WinHttpOpen(L"AltTabPlus", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session)
            return response;
        WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
        HINTERNET connection = WinHttpConnect(session, hostText.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET request = connection
                                ? WinHttpOpenRequest(connection, L"GET", pathText.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                : nullptr;
        if (request &&
            WinHttpSendRequest(request, headerText.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headerText.c_str(),
                               headerText.empty() ? 0 : static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(request, nullptr))
        {
            DWORD status = 0;
            DWORD size   = sizeof(status);
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
            response.status = status;
            DWORD available = 0;
            while (status == 200 && WinHttpQueryDataAvailable(request, &available) && available > 0)
            {
                if (response.body.size() + available > maxBytes)
                {
                    response.tooBig = true;
                    break;
                }
                const auto offset = response.body.size();
                response.body.resize(offset + available);
                DWORD read = 0;
                if (!WinHttpReadData(request, response.body.data() + offset, available, &read) || read == 0)
                {
                    response.body.resize(offset);
                    response.status = 0; // a cut-off body isn't a usable answer
                    break;
                }
                response.body.resize(offset + read);
            }
        }
        if (request)
            WinHttpCloseHandle(request);
        if (connection)
            WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return response;
    }
}
