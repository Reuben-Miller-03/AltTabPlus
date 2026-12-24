#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Settings/SettingsEditor.h"
#include "SettingsHost.h"

namespace AltTabPlus::Engine
{
    class EngineCore;
}

namespace winrt::AltTabPlus_UI::implementation
{
    struct SettingItem;
}

namespace AltTabPlus::UI
{
    // The settings window, generated from the settings registry: one page
    // per category after Home, one card per setting with the right control for it, grouped under
    // section headings, the page's advanced settings under "More options", search across every
    // setting (jumping to and highlighting it), a "Saved, Undo" message, and reset per setting or
    // page. Every change is saved at once through SettingsEditor; the running switcher picks it
    // up from the file. Customise this look, a page inside Appearance, has the theme editor, the
    // layout editor and the card designer, which keeps its work while you visit other
    // pages; the window asks to save that work when it closes.
    //
    // The window is SettingsShell.xaml; registry settings are SettingItem view models shown
    // through its card templates; the theme tiles, app lists and other sections are their own XAML
    // controls (LookPicker, AppListEditor, BackupPage, ...) placed among the cards, that reach the window through
    // SettingsHost. This class is the controller. It uses the standard Windows look: the switcher's theme is for the
    // switcher. `settingsFolderChanged` tells the app to watch a moved settings folder.
    // UI thread only.
    class SettingsWindow final : public SettingsHost
    {
    public:
        explicit SettingsWindow(Engine::EngineCore* engine = nullptr, std::function<void()> settingsFolderChanged = {});
        ~SettingsWindow();

        SettingsWindow(const SettingsWindow&)            = delete;
        SettingsWindow& operator=(const SettingsWindow&) = delete;

        // Opens the window, or brings it to the front if it's already open.
        void Show();
        // Opens straight at one setting (e.g. from a notification about it).
        void ShowSetting(std::string_view key);
        // Developer tool (--settings-snapshot): shows every page at `width` DIPs in the given theme
        // ("light", "dark" or "" for Windows'), saves each as a PNG in `folder`, and writes
        // names.txt listing controls without a UI Automation name. UI thread.
        winrt::Windows::Foundation::IAsyncAction SnapshotPagesAsync(std::filesystem::path folder, int width,
                                                                    std::wstring theme);
        // Developer tool (--designer-snapshot): the layout designer page on the current layout
        // (its panel template when `panel`) as a PNG, plus `<path>.names.txt` (unnamed controls).
        winrt::Windows::Foundation::IAsyncOperation<bool> SnapshotDesignerAsync(std::wstring path, bool panel);
        // The app's own part of the Diagnostics page (version, profile, first-frame timings).
        void SetDiagnosticsProvider(std::function<Settings::Json()> provider)
        {
            m_appDiagnostics = std::move(provider);
        }
        // "Check now": looks for a release and answers with a sentence.
        void SetUpdateCheck(std::function<void(std::function<void(std::wstring)>)> check)
        {
            m_checkForUpdates = std::move(check);
        }
        // What the "Restart as administrator" button does.
        void SetRestartElevated(std::function<void()> restart) { m_restartElevated = std::move(restart); }

        // SettingsHost
        HWND Hwnd() const override;
        winrt::Microsoft::UI::Xaml::XamlRoot Root() const override;
        Engine::EngineCore* SwitcherEngine() const override { return m_engine; }
        Settings::SettingsEditor& Editor() override { return *m_editor; }
        const Settings::SettingsRegistry& Registry() const override { return m_registry; }
        void Notify(bool success, const std::wstring& title, const std::wstring& message) override;
        void ReloadAfterOutsideChange() override;
        void SettingsFolderChanged() override;
        void RedrawPage() override;
        void SetSetting(const std::string& key, Settings::Json value) override;
        void OpenLayoutDesigner(const std::string& layout) override;

    private:
        struct Ui;
        using ItemPtr = winrt::com_ptr<winrt::AltTabPlus_UI::implementation::SettingItem>;
        // The items of a page's card list: SettingItem view models, and elements shown as they are.
        using SettingList =
            winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable>;
        void Build();
        void BuildTitleBar();
        void LoadEditor();
        // The small "Saved, Undo" message after a change.
        void ShowSaved();
        void HideSaved();
        void UndoLast();

        void RebuildPages();
        void ShowHome();
        // A page of m_pages, or one of its sub-pages.
        void ShowPage(std::size_t index, std::optional<std::size_t> subpage = std::nullopt);
        void ShowPageSoon(std::string_view page, std::string_view subpage);
        const Settings::SettingsPage& ShownPage() const;
        std::optional<std::size_t> SubpageOf(std::size_t page, std::string_view title) const;
        bool OnSubpage(std::string_view title) const;
        void ClearPage(bool settingsPage);
        void ShowCards(const SettingList& list);
        void FillPage(const Settings::SettingsPage& page, const SettingList& list);
        void FillSubpage(const Settings::SettingsPage& page, const SettingList& list);
        void FillMoreOptions(const Settings::SettingsPage& page);
        void FillCustomise(const SettingList& list);

        void AppendCard(const SettingList& list, const ItemPtr& item);
        void AppendInside(const ItemPtr& owner, const ItemPtr& item);
        void AppendHeading(const SettingList& list, const std::wstring& text);
        // `key`: the setting it edits, for search. `refresh` runs after every change.
        void AppendPart(const SettingList& list, std::string key,
                        const winrt::Microsoft::UI::Xaml::FrameworkElement& element,
                        std::function<void()> refresh = {});
        void AppendSetting(const Settings::SettingsPage& page, const Settings::SettingDefinition& definition,
                           const SettingList& list);
        void AppendGroup(const SettingList& list, const std::string& name);
        void AppendLook(const SettingList& list, const std::string& key, int rows);
        void AppendLookPreview(const SettingList& list);
        void AppendShortcuts(const SettingList& list, std::wstring_view part);
        void AppendProfiles(const SettingList& list);
        void AppendBackup(const SettingList& list, std::wstring_view part);
        void AppendAttention(const SettingList& list);
        void AppendStartupCards(const SettingList& list);
        void AppendMemoryCards(const SettingList& list);
        void AppendFileCards(const SettingList& list);
        void AppendAbout(const SettingList& list);
        void AppendSubpageCards(const SettingList& list, std::string_view after);

        ItemPtr MakeItem(const Settings::SettingDefinition& definition);
        ItemPtr MakeFullscreenItem();
        ItemPtr MakeCheckNowItem();
        static ItemPtr MakeAction(const std::wstring& glyph, const std::wstring& header,
                                  const std::wstring& description, const std::wstring& button,
                                  std::function<void()> action, bool inside = false);
        std::vector<std::string> NamedChoices(const Settings::SettingDefinition& definition) const;

        // The header's breadcrumb: the page, and the sub-page when one is shown.
        void SetTitle(std::vector<std::wstring> crumbs);
        // From a sub-page back to its page (back button, Alt+Left, mouse back button); false when
        // there is nowhere to go up to.
        bool GoUp();
        void AnimatePageIn(int32_t tag);
        void SelectNavItem(int32_t tag);
        void ShowDesigner();
        bool DesignerShown() const;
        void GrowForDesigner();
        winrt::fire_and_forget AskToSaveDesigner();
        void SavePlacement();
        void RestorePlacement();

        void Changed(const std::string& key, Settings::Json value);
        void Changed(const std::vector<std::pair<std::string, Settings::Json>>& values); // one undo step
        void ResetSetting(const std::string& key);
        void ResetSettings(const std::vector<std::string>& keys);
        void ReloadItems();
        void Refresh();
        void Highlight(const std::string& key);
        void EditAsJson();

        std::unique_ptr<Ui> m_ui;
        Settings::SettingsRegistry m_registry;
        std::unique_ptr<Settings::ConfigFile> m_file;
        std::unique_ptr<Settings::SettingsEditor> m_editor;
        std::vector<Settings::SettingsPage> m_pages;
        std::size_t m_page = 0;
        std::optional<std::size_t> m_subpage; // a sub-page of m_pages[m_page] is shown
        bool m_onHome      = true;
        bool m_building    = false; // filling controls: their change events aren't the user's
        int m_customiseTab = 0;     // Customise this look: colours, layout or card
        std::function<Settings::Json()> m_appDiagnostics;
        std::function<void()> m_folderChanged;
        std::function<void()> m_restartElevated;
        std::function<void(std::function<void(std::wstring)>)> m_checkForUpdates;
        Engine::EngineCore* m_engine = nullptr;
    };
}
