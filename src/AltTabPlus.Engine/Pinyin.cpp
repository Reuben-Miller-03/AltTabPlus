#include "Pinyin.h"

#include <Windows.h>
#include <icu.h>

#include <algorithm>

#include "AltTabPlus.Common/Log.h"

#pragma comment(lib, "icu.lib")

namespace AltTabPlus::Engine
{
    namespace
    {
        bool IsChinese(wchar_t c) noexcept
        {
            return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF);
        }
    }

    Pinyin::~Pinyin()
    {
        if (m_converter)
            utrans_close(static_cast<UTransliterator*>(m_converter));
    }

    bool Pinyin::HasChinese(std::wstring_view text) noexcept
    {
        return std::any_of(text.begin(), text.end(), IsChinese);
    }

    std::wstring_view Pinyin::Of(const std::wstring& text)
    {
        if (m_failed || !HasChinese(text))
            return {};
        const auto [found, added] = m_cache.try_emplace(text);
        if (added)
            found->second = Convert(text);
        return found->second;
    }

    void Pinyin::Trim()
    {
        if (m_cache.size() > 500)
            m_cache.clear();
    }

    std::wstring Pinyin::Convert(std::wstring_view text)
    {
        UErrorCode error = U_ZERO_ERROR;
        if (!m_converter)
        {
            const std::u16string id = u"Han-Latin; Latin-ASCII";
            m_converter =
                utrans_openU(id.c_str(), static_cast<int32_t>(id.size()), UTRANS_FORWARD, nullptr, 0, nullptr, &error);
            if (U_FAILURE(error) || !m_converter)
            {
                ATP_LOG_WARN("Pinyin search is off: Windows can't convert Chinese text ({})", static_cast<int>(error));
                m_failed    = true;
                m_converter = nullptr;
                return {};
            }
        }
        // One character at a time, so each syllable starts with a capital and Latin text around
        // it stays as it is ("微信 WeChat" → "WeiXin WeChat").
        std::wstring result;
        for (const wchar_t c : text)
        {
            if (!IsChinese(c))
            {
                result.push_back(c);
                continue;
            }
            char16_t buffer[32] = {static_cast<char16_t>(c)};
            int32_t length      = 1;
            int32_t limit       = 1;
            error               = U_ZERO_ERROR;
            utrans_transUChars(static_cast<UTransliterator*>(m_converter), buffer, &length,
                               static_cast<int32_t>(std::size(buffer)), 0, &limit, &error);
            if (U_FAILURE(error))
                continue;
            bool first = true;
            for (int32_t i = 0; i < std::min<int32_t>(length, static_cast<int32_t>(std::size(buffer))); ++i)
            {
                const auto letter = static_cast<wchar_t>(buffer[i]);
                if (letter == L' ')
                    continue;
                result.push_back(first ? static_cast<wchar_t>(towupper(letter)) : letter);
                first = false;
            }
        }
        return result;
    }
}
