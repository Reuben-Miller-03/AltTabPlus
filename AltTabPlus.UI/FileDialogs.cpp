#include "pch.h"

#include "FileDialogs.h"

#include <ShObjIdl.h>

namespace AltTabPlus::UI
{
    namespace
    {
        void SetTypes(IFileDialog* dialog, const std::vector<FileType>& types)
        {
            if (types.empty())
                return;
            std::vector<COMDLG_FILTERSPEC> specs;
            for (const auto& type : types)
                specs.push_back({type.name.c_str(), type.pattern.c_str()});
            dialog->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
            // The extension the first type uses, added to a typed name without one.
            const auto& pattern = types.front().pattern;
            if (pattern.size() > 2 && pattern.starts_with(L"*."))
                dialog->SetDefaultExtension(pattern.c_str() + 2);
        }

        std::optional<std::filesystem::path> Run(IFileDialog* dialog, HWND owner)
        {
            if (FAILED(dialog->Show(owner)))
                return std::nullopt; // cancelled
            winrt::com_ptr<IShellItem> item;
            if (FAILED(dialog->GetResult(item.put())))
                return std::nullopt;
            PWSTR path = nullptr;
            if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                return std::nullopt;
            std::filesystem::path result(path);
            CoTaskMemFree(path);
            return result;
        }
    }

    std::optional<std::filesystem::path> PickOpenFile(HWND owner, const std::wstring& title,
                                                      const std::vector<FileType>& types)
    {
        auto dialog = winrt::try_create_instance<IFileOpenDialog>(CLSID_FileOpenDialog);
        if (!dialog)
            return std::nullopt;
        dialog->SetTitle(title.c_str());
        SetTypes(dialog.get(), types);
        FILEOPENDIALOGOPTIONS options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        return Run(dialog.get(), owner);
    }

    std::optional<std::filesystem::path> PickSaveFile(HWND owner, const std::wstring& title,
                                                      const std::vector<FileType>& types,
                                                      const std::wstring& defaultName)
    {
        auto dialog = winrt::try_create_instance<IFileSaveDialog>(CLSID_FileSaveDialog);
        if (!dialog)
            return std::nullopt;
        dialog->SetTitle(title.c_str());
        SetTypes(dialog.get(), types);
        dialog->SetFileName(defaultName.c_str());
        FILEOPENDIALOGOPTIONS options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
        return Run(dialog.get(), owner);
    }

    std::optional<std::filesystem::path> PickFolder(HWND owner, const std::wstring& title)
    {
        auto dialog = winrt::try_create_instance<IFileOpenDialog>(CLSID_FileOpenDialog);
        if (!dialog)
            return std::nullopt;
        dialog->SetTitle(title.c_str());
        FILEOPENDIALOGOPTIONS options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        return Run(dialog.get(), owner);
    }
}
