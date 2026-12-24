#pragma once

#include <filesystem>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::Common
{
    // User-facing text. Every string the user sees is looked up by a
    // stable id with its English text written inline at the call site:
    //
    //     Tr("tray.quit", L"&Quit AltTabPlus")
    //
    // so English is always complete and nothing breaks when a translation lacks an id. A
    // language's strings are a flat JSON object {"id": "text"} in <folder>/<tag>.json (e.g.
    // strings/de.json next to the exe). The pseudo-locale "qps-ploc" needs no file: it
    // accents every letter, brackets the text and makes it about a third longer, to show text
    // that isn't going through Tr and controls too narrow for longer languages.
    // Set the language at startup (UI thread); lookups are then read-only and safe anywhere.
    namespace Localization
    {
        inline constexpr std::string_view kPseudoLocale = "qps-ploc";

        // Loads `tag` ("en-US", "qps-ploc", "system" = the Windows display language) from
        // `folder`. Unknown tags or missing files fall back to English. Returns the tag in use.
        std::string SetLanguage(std::string_view tag, const std::filesystem::path& folder);
        const std::string& Language();

        // The text for `id` in the current language, else `english`.
        std::wstring Tr(std::string_view id, std::wstring_view english);

        // Fills {0}, {1}, … in translated text (word order differs between languages, so
        // sentences are never built by concatenation).
        std::wstring Format(std::wstring text, std::initializer_list<std::wstring> arguments);

        // English text → pseudo-localised text. Placeholders in braces ({0}) and access-key
        // ampersands stay recognisable.
        std::wstring Pseudo(std::wstring_view english);

        // Languages with a strings file in `folder`, after English and the pseudo-locale.
        std::vector<std::string> Available(const std::filesystem::path& folder);

        // A language's own name for itself ("de" → "Deutsch"), for the list to choose from.
        std::wstring NativeName(std::string_view tag);
    }

    using Localization::Tr;
}
