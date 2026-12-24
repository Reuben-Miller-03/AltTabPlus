#include "StringConvert.h"

#include <Windows.h>

#include <climits>
#include <stdexcept>

namespace AltTabPlus::Common
{
    namespace
    {
        int CheckedLength(size_t length)
        {
            if (length > static_cast<size_t>(INT_MAX))
            {
                throw std::length_error("string too long to convert");
            }
            return static_cast<int>(length);
        }
    }

    std::string ToUtf8(std::wstring_view text)
    {
        if (text.empty())
        {
            return {};
        }
        const int sourceLength = CheckedLength(text.size());
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), sourceLength, nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), sourceLength, result.data(), size, nullptr, nullptr);
        return result;
    }

    std::wstring ToUtf16(std::string_view text)
    {
        if (text.empty())
        {
            return {};
        }
        const int sourceLength = CheckedLength(text.size());
        const int size         = MultiByteToWideChar(CP_UTF8, 0, text.data(), sourceLength, nullptr, 0);
        std::wstring result(static_cast<size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), sourceLength, result.data(), size);
        return result;
    }
}
