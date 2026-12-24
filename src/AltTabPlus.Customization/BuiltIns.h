#pragma once

#include <string_view>
#include <vector>

namespace AltTabPlus::Customization
{
    // A read-only file shipped inside the app. Users duplicate
    // these to make their own; a user file can't replace a built-in of the same name.
    struct BuiltInFile
    {
        std::string_view name; // e.g. "dark"
        std::string_view json;
    };

    const std::vector<BuiltInFile>& BuiltInThemes();
    const std::vector<BuiltInFile>& BuiltInLayouts();
    const std::vector<BuiltInFile>& BuiltInKeymaps();

    inline constexpr std::string_view kDefaultTheme  = "windows-default";
    inline constexpr std::string_view kDefaultLayout = "grid";
    inline constexpr std::string_view kDefaultKeymap = "windows";
}
