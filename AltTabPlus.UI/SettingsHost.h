#pragma once

#include <string>

#include "AltTabPlus.Settings/Json.h"

namespace AltTabPlus::Engine
{
    class EngineCore;
}
namespace AltTabPlus::Settings
{
    class SettingsEditor;
    class SettingsRegistry;
}

namespace AltTabPlus::UI
{
    // What a settings section (a XAML page inside the settings window, e.g. BackupPage) needs
    // from the window around it. SettingsWindow implements it; sections get it through their
    // Attach call before they are shown. UI thread only.
    class SettingsHost
    {
    public:
        virtual ~SettingsHost() = default;

        virtual HWND Hwnd() const                                  = 0;
        virtual winrt::Microsoft::UI::Xaml::XamlRoot Root() const  = 0;
        virtual Engine::EngineCore* SwitcherEngine() const         = 0; // null in snapshots without one
        virtual Settings::SettingsEditor& Editor()                 = 0;
        virtual const Settings::SettingsRegistry& Registry() const = 0;

        // The result of an action, in the info bar at the top of the page.
        virtual void Notify(bool success, const std::wstring& title, const std::wstring& message) = 0;
        // settings.json was replaced (restore, new folder): reload and show every page again.
        virtual void ReloadAfterOutsideChange() = 0;
        // The settings folder moved: the app watches the new one.
        virtual void SettingsFolderChanged() = 0;
        // Builds the current page again, keeping the scroll position.
        virtual void RedrawPage() = 0;
        // A setting changed from a section (e.g. the editors switching to a "-custom" copy).
        virtual void SetSetting(const std::string& key, Settings::Json value) = 0;
        // The layout designer page on `layout` (it keeps unsaved work on another layout).
        virtual void OpenLayoutDesigner(const std::string& layout) = 0;
    };
}
