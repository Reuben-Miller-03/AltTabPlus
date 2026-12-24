#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

namespace AltTabPlus::Engine
{
    // How Chinese text is typed on a Latin keyboard, for search: L"微信" gives L"WeiXin" (tones
    // dropped, a capital per character, so the matcher also finds it by initials: "wx"). Uses the
    // ICU that ships with Windows. Characters with several readings get their most common one.
    //
    // Results are cached: titles repeat from one key press to the next. Engine thread only.
    class Pinyin
    {
    public:
        Pinyin() = default;
        ~Pinyin();
        Pinyin(const Pinyin&)            = delete;
        Pinyin& operator=(const Pinyin&) = delete;

        // Empty when `text` has no Chinese characters (or Windows can't convert them). The view
        // is valid until the next Trim().
        std::wstring_view Of(const std::wstring& text);
        // Drops the cache once it has grown past a few hundred titles. Call when no view is in use.
        void Trim();

        static bool HasChinese(std::wstring_view text) noexcept;

    private:
        std::wstring Convert(std::wstring_view text);

        void* m_converter = nullptr; // a UTransliterator, opened the first time it's needed
        bool m_failed     = false;
        std::unordered_map<std::wstring, std::wstring> m_cache;
    };
}
