#pragma once

#include "AppListEditor.g.h"

#include <filesystem>
#include <map>
#include <string>

#include "Loc.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See AppListEditor.idl and AppListEditor.xaml.
    struct AppListEditor : AppListEditorT<AppListEditor>
    {
        AppListEditor() = default;

        // Edits the StringList setting `key` (exe names).
        void Attach(::AltTabPlus::UI::SettingsHost& host, std::string key);
        // The setting may have changed.
        void Refresh();

        void OnMenuOpening(Windows::Foundation::IInspectable const&, Windows::Foundation::IInspectable const&);

    private:
        void FindOpenApps();
        // Names and pictures of the apps in the list, read off the UI thread.
        fire_and_forget FillInAsync(std::vector<std::wstring> files, int number);
        void Add(const std::filesystem::path& program);
        void Remove(const std::string& name);

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
        std::string m_key;
        std::vector<std::string> m_shown;
        struct Row
        {
            Microsoft::UI::Xaml::Controls::Border icon{nullptr};
            Microsoft::UI::Xaml::Controls::TextBlock name{nullptr};
            Microsoft::UI::Xaml::Controls::Button remove{nullptr};
        };
        std::map<std::wstring, Row> m_rows; // by exe name in lower case
        int m_filling = 0;                  // a newer list replaces one still being filled in
        // Programs with a window open, and ones just added: exe name in lower case → its path.
        std::map<std::wstring, std::filesystem::path> m_open;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct AppListEditor : AppListEditorT<AppListEditor, implementation::AppListEditor>
    {
    };
}
