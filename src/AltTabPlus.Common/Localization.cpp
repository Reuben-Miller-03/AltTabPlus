#include "Localization.h"

#include <Windows.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "Log.h"
#include "StringConvert.h"

namespace AltTabPlus::Common::Localization
{
    namespace
    {
        std::string g_language = "en-US";
        std::map<std::string, std::wstring, std::less<>> g_strings;
        bool g_pseudo = false;

        std::string SystemLanguage()
        {
            wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
            ULONG count = 0, size = LOCALE_NAME_MAX_LENGTH;
            // The first UI language, as "en-US" (the list is double-null terminated).
            if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, name, &size) && name[0])
                return ToUtf8(name);
            return "en-US";
        }

        // The files to try for a tag, the closest first: "de-AT" falls back to "de". Chinese goes
        // by script, not region: "zh-CN" and "zh-SG" are zh-Hans; Traditional (zh-TW, zh-HK)
        // isn't readable enough as Simplified to fall back to it.
        std::vector<std::string> FileTags(const std::string& wanted)
        {
            std::vector<std::string> tags{wanted};
            if (wanted == "zh" || wanted.rfind("zh-Hans", 0) == 0 || wanted == "zh-CN" || wanted == "zh-SG")
                tags.push_back("zh-Hans");
            else if (wanted.rfind("zh-", 0) == 0)
                tags.push_back("zh-Hant");
            else if (const auto dash = wanted.find('-'); dash != std::string::npos)
                tags.push_back(wanted.substr(0, dash));
            return tags;
        }

        // A flat {"id": "text"} JSON object. Kept dependency-free (Common has no JSON library):
        // strings with \" \\ \n \t \uXXXX escapes, nothing nested.
        std::map<std::string, std::wstring, std::less<>> ParseTable(const std::string& text)
        {
            std::map<std::string, std::wstring, std::less<>> table;
            std::size_t i   = text.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0; // skip a UTF-8 byte-order mark
            const auto skip = [&]
            {
                while (i < text.size() && (std::isspace(static_cast<unsigned char>(text[i])) || text[i] == ',' ||
                                           text[i] == '{' || text[i] == '}' || text[i] == ':'))
                    ++i;
            };
            const auto string = [&](std::string& out) -> bool
            {
                if (i >= text.size() || text[i] != '"')
                    return false;
                ++i;
                while (i < text.size() && text[i] != '"')
                {
                    char c = text[i++];
                    if (c == '\\' && i < text.size())
                    {
                        const char e = text[i++];
                        if (e == 'n')
                            c = '\n';
                        else if (e == 't')
                            c = '\t';
                        else if (e == 'u' && i + 4 <= text.size())
                        {
                            const auto code = static_cast<wchar_t>(std::stoul(text.substr(i, 4), nullptr, 16));
                            i += 4;
                            out += ToUtf8(std::wstring(1, code));
                            continue;
                        }
                        else
                            c = e;
                    }
                    out += c;
                }
                ++i;
                return true;
            };
            while (true)
            {
                skip();
                std::string key, value;
                if (!string(key))
                    break;
                skip();
                if (!string(value))
                    break;
                table[key] = ToUtf16(value);
            }
            return table;
        }
    }

    std::string SetLanguage(std::string_view tag, const std::filesystem::path& folder)
    {
        std::string wanted = tag.empty() || tag == "system" ? SystemLanguage() : std::string(tag);
        g_strings.clear();
        g_pseudo   = wanted == kPseudoLocale;
        g_language = "en-US";
        if (g_pseudo)
        {
            g_language = wanted;
            return g_language;
        }
        if (wanted.rfind("en", 0) == 0)
            return g_language;
        for (const std::string& candidate : FileTags(wanted))
        {
            std::ifstream file(folder / (ToUtf16(candidate) + L".json"), std::ios::binary);
            if (!file)
                continue;
            std::stringstream text;
            text << file.rdbuf();
            g_strings  = ParseTable(text.str());
            g_language = candidate;
            ATP_LOG_INFO("Language: {} ({} strings)", candidate, g_strings.size());
            return g_language;
        }
        return g_language;
    }

    const std::string& Language()
    {
        return g_language;
    }

    std::wstring Tr(std::string_view id, std::wstring_view english)
    {
        if (g_pseudo)
            return Pseudo(english);
        if (const auto found = g_strings.find(id); found != g_strings.end())
            return found->second;
        return std::wstring(english);
    }

    std::wstring Format(std::wstring text, std::initializer_list<std::wstring> arguments)
    {
        std::size_t index = 0;
        for (const auto& argument : arguments)
        {
            const std::wstring placeholder = L"{" + std::to_wstring(index++) + L"}";
            for (auto at = text.find(placeholder); at != std::wstring::npos;
                 at      = text.find(placeholder, at + argument.size()))
                text.replace(at, placeholder.size(), argument);
        }
        return text;
    }

    std::wstring Pseudo(std::wstring_view english)
    {
        static const std::map<wchar_t, wchar_t> accents = {
            {L'a', L'å'}, {L'b', L'ƀ'}, {L'c', L'ç'}, {L'd', L'ð'}, {L'e', L'é'}, {L'g', L'ĝ'},
            {L'h', L'ĥ'}, {L'i', L'î'}, {L'j', L'ĵ'}, {L'k', L'ķ'}, {L'l', L'ļ'}, {L'n', L'ñ'},
            {L'o', L'ö'}, {L'r', L'ŕ'}, {L's', L'š'}, {L't', L'ţ'}, {L'u', L'û'}, {L'w', L'ŵ'},
            {L'y', L'ý'}, {L'z', L'ž'}, {L'A', L'Å'}, {L'C', L'Ç'}, {L'E', L'É'}, {L'I', L'Î'},
            {L'N', L'Ñ'}, {L'O', L'Ö'}, {L'S', L'Š'}, {L'U', L'Û'}, {L'Y', L'Ý'}, {L'Z', L'Ž'}};
        std::wstring out   = L"[";
        int letters        = 0;
        bool inPlaceholder = false;
        for (const wchar_t c : english)
        {
            if (c == L'{')
                inPlaceholder = true;
            if (c == L'}')
                inPlaceholder = false;
            const auto found = accents.find(c);
            out += !inPlaceholder && found != accents.end() ? found->second : c;
            if (iswalpha(c))
                ++letters;
        }
        // About a third longer: German and Finnish run that much longer than English.
        for (int i = 0; i < (letters + 2) / 3; ++i)
            out += L"·";
        out += L"]";
        return out;
    }

    std::vector<std::string> Available(const std::filesystem::path& folder)
    {
        std::vector<std::string> tags{"en-US", std::string(kPseudoLocale)};
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        {
            const std::string tag = ToUtf8(entry.path().stem().wstring());
            if (entry.path().extension() == L".json" && tag != "en-US") // en-US.json is for translators
                tags.push_back(tag);
        }
        std::sort(tags.begin() + 2, tags.end());
        return tags;
    }

    std::wstring NativeName(std::string_view tag)
    {
        if (tag == kPseudoLocale)
            return L"Test (qps-ploc)";
        const std::wstring wide = ToUtf16(tag);
        wchar_t name[128]       = {};
        // The language with its script where that matters ("中文(简体)"), without the region for
        // files that have none.
        if (GetLocaleInfoEx(wide.c_str(), LOCALE_SNATIVEDISPLAYNAME, name, static_cast<int>(std::size(name))) <= 1)
            return wide;
        name[0] = static_cast<wchar_t>(towupper(name[0])); // "français"
        return name;
    }
}
