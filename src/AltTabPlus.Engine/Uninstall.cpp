#include "Uninstall.h"

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Integrations/BrowserHost.h"
#include "UserFiles.h"

namespace AltTabPlus::Engine
{
    namespace
    {
        bool IsOurs(const std::filesystem::path& entry)
        {
            return IsAltTabPlusEntry(entry.filename().wstring());
        }

        // Removes one of our entries from a folder that also holds other people's files. A folder
        // called "packages" could be theirs, so only the packages we installed go from it.
        void RemoveOwn(const std::filesystem::path& own, std::error_code& error)
        {
            if (own.filename() != L"packages")
            {
                std::filesystem::remove_all(own, error);
                return;
            }
            for (const auto& package : Customization::InstalledPackages(Customization::Catalog(own.parent_path())))
                std::filesystem::remove_all(package.folder, error);
            std::filesystem::remove(own, error); // only if that emptied it
            error.clear();
        }

        void NoteProblem(const std::filesystem::path& path, const std::error_code& error, UninstallResult& result)
        {
            if (!error)
                return;
            result.ok = false;
            result.problems.push_back("Couldn't remove " + Common::ToUtf8(path.wstring()) + ": " + error.message());
        }

        // Removes the folder. With `onlyOurs`, only what's ours in it, and the folder itself only
        // if that emptied it.
        void RemoveFolder(const std::filesystem::path& folder, bool onlyOurs, UninstallResult& result)
        {
            std::error_code error;
            if (folder.empty() || !std::filesystem::exists(folder, error))
                return;
            if (!onlyOurs)
            {
                std::filesystem::remove_all(folder, error);
                NoteProblem(folder, error, result);
                return;
            }
            std::vector<std::filesystem::path> own;
            for (const auto& entry : std::filesystem::directory_iterator(folder, error))
            {
                if (IsOurs(entry.path()))
                    own.push_back(entry.path());
            }
            for (const auto& path : own)
            {
                RemoveOwn(path, error);
                NoteProblem(path, error, result);
            }
            if (std::filesystem::is_empty(folder, error))
            {
                std::filesystem::remove(folder, error);
                NoteProblem(folder, error, result);
            }
        }
    }

    UninstallResult Uninstall(const UninstallPlan& plan)
    {
        UninstallResult result;
        if (plan.startup.IsEnabled() && !plan.startup.Disable())
        {
            result.ok = false;
            result.problems.push_back("Couldn't remove the Start with Windows entry");
        }
        // The browser extension's host registration (HKCU keys pointing at our manifests).
        if (!plan.localFolder.empty())
            Integrations::UnregisterBrowserHost(plan.localFolder / "browser");
        std::error_code error;
        const bool sameFolder =
            !plan.settingsFolder.empty() && std::filesystem::equivalent(plan.localFolder, plan.settingsFolder, error);
        if (plan.removeSettings && !sameFolder)
            RemoveFolder(plan.settingsFolder, true, result);
        if (plan.removeSettings || !sameFolder)
        {
            RemoveFolder(plan.localFolder, !plan.removeSettings, result);
        }
        else
        {
            // Keep the settings, which live in the local folder: remove only logs, dumps and the
            // files with window titles in them.
            for (const wchar_t* item : {L"logs", L"crashes", L"browser", L"location.json", L"last-update-check.txt"})
                std::filesystem::remove_all(plan.localFolder / item, error);
            for (const auto file : kPrivateFiles)
                std::filesystem::remove(plan.localFolder / file, error);
        }
        return result;
    }
}
