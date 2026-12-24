#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Package.h"

namespace AltTabPlus::UI
{
    // The package flows, shared by the settings window and the layout
    // designer. Both run on the UI thread and do the file work (checking, unpacking, writing the
    // zip) on the thread pool, so a 200 MB package never freezes the window. `report` is called
    // on the UI thread with the outcome (success, title, details); null shows it in a dialog.
    using PackageReport = std::function<void(bool ok, const std::wstring& title, const std::wstring& message)>;

    // Picks an .alttabpack, shows what installing it would add (and every problem found), and
    // installs it when the user agrees.
    winrt::fire_and_forget InstallPackageWithPrompt(winrt::Microsoft::UI::Xaml::XamlRoot root, HWND owner,
                                                    PackageReport report);

    // Something to check about an inspected package beyond the package's own checks (that a
    // gallery download is the package the gallery listed); "" when it's fine.
    using PackageCheck = std::function<std::string(const Customization::PackagePlan&)>;

    // The same prompt for a file already on disk; `deleteAfter` removes it however it ends.
    winrt::fire_and_forget InstallPackageFile(winrt::Microsoft::UI::Xaml::XamlRoot root, std::filesystem::path file,
                                              PackageReport report, PackageCheck check, bool deleteAfter);

    struct PackageSelection
    {
        std::vector<std::string> themes, layouts, keymaps;
    };

    // "Save as package": name, id, version and author, which themes, layouts and keymaps to
    // include (`preselected` ticked), then where to save it.
    winrt::fire_and_forget SaveAsPackage(winrt::Microsoft::UI::Xaml::XamlRoot root, HWND owner,
                                         PackageSelection preselected, PackageReport report);
}
