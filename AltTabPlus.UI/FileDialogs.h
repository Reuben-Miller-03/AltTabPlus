#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace AltTabPlus::UI
{
    // The standard Windows open/save/folder dialogs (IFileDialog), modal to `owner`. Used
    // instead of the WinRT pickers, which need extra set-up in an unpackaged app. UI thread only;
    // nullopt when the user cancels.
    struct FileType
    {
        std::wstring name;    // "AltTabPlus backup"
        std::wstring pattern; // "*.alttabplus"
    };

    std::optional<std::filesystem::path> PickOpenFile(HWND owner, const std::wstring& title,
                                                      const std::vector<FileType>& types);
    std::optional<std::filesystem::path> PickSaveFile(HWND owner, const std::wstring& title,
                                                      const std::vector<FileType>& types,
                                                      const std::wstring& defaultName);
    std::optional<std::filesystem::path> PickFolder(HWND owner, const std::wstring& title);
}
