#include "UserFiles.h"

#include <algorithm>

namespace AltTabPlus::Engine
{
    namespace
    {
        // `<stem>.json`, or a kept or half-written copy of it (`<stem>.invalid.json`,
        // `<stem>.v1.json`, `<stem>.json.tmp`) or its schema (`<stem>.schema.json`).
        bool IsJsonNamed(std::wstring_view name, std::wstring_view stem)
        {
            return name.size() > stem.size() && name.starts_with(stem) && name[stem.size()] == L'.' &&
                   (name.ends_with(L".json") || name.ends_with(L".json.tmp"));
        }

        std::wstring_view Stem(std::wstring_view file)
        {
            return file.substr(0, file.rfind(L'.'));
        }
    }

    bool IsWatchedUserFile(const std::filesystem::path& folder, const std::filesystem::path& path)
    {
        const std::wstring relative  = path.lexically_relative(folder).generic_wstring();
        const std::size_t separator  = relative.find(L'/');
        const std::wstring_view name = std::wstring_view(relative).substr(0, separator);
        if (separator == std::wstring::npos)
        {
            return std::ranges::any_of(kUserFiles,
                                       [&](const UserFile& file) { return file.watched && file.name == name; });
        }
        return std::ranges::find(kUserFolders, name) != std::end(kUserFolders);
    }

    bool IsAltTabPlusEntry(const std::wstring& name)
    {
        constexpr std::wstring_view others[]  = {L"backups", L"logs",          L"crashes",
                                                 L"browser", L"location.json", L"last-update-check.txt"};
        constexpr std::wstring_view schemas[] = {L"theme", L"layout", L"keymap", L"package"};
        if (std::ranges::find(kUserFolders, name) != std::end(kUserFolders) ||
            std::ranges::find(others, name) != std::end(others))
        {
            return true;
        }
        const auto named = [&](std::wstring_view file) { return IsJsonNamed(name, Stem(file)); };
        return std::ranges::any_of(kUserFiles, [&](const UserFile& file) { return named(file.name); }) ||
               std::ranges::any_of(kPrivateFiles, named) ||
               std::ranges::any_of(schemas, [&](std::wstring_view kind)
                                   { return name == std::wstring(kind) + L".schema.json"; });
    }
}
