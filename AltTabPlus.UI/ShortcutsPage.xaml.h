#pragma once

#include "ChordChip.g.h"
#include "PresetEntry.g.h"
#include "ShortcutEntry.g.h"
#include "ShortcutsPage.g.h"
#include "WorkspaceEntry.g.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/KeymapEditor.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Presets.h"
#include "AltTabPlus.Customization/Workspaces.h"
#include "Loc.h"
#include "RecordDialog.xaml.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"
#include "SettingsUi.h"

namespace winrt::AltTabPlus_UI::implementation
{
    using EntryVector = Windows::Foundation::Collections::IVector<Windows::Foundation::IInspectable>;

    // See ShortcutsPage.idl. The view models are made in C++ by ShortcutsPage, never from XAML.
    struct ChordChip : ChordChipT<ChordChip>
    {
        struct Fields
        {
            std::wstring command;
            int index = 0;
            std::wstring text;
            EntryVector keys{nullptr};
            std::wstring changeName;
        };
        explicit ChordChip(Fields fields) : m_fields(std::move(fields)) {}

        hstring Command() const { return hstring(m_fields.command); }
        int32_t Index() const noexcept { return m_fields.index; }
        hstring Text() const { return hstring(m_fields.text); }
        EntryVector Keys() const { return m_fields.keys; }
        hstring ChangeName() const { return hstring(m_fields.changeName); }

    private:
        Fields m_fields;
    };

    struct ShortcutEntry : ShortcutEntryT<ShortcutEntry>
    {
        struct Fields
        {
            std::wstring command;
            std::wstring title;
            std::wstring detail;
            std::wstring glyph;
            EntryVector chords{nullptr};
            std::wstring addName;
            bool canReset  = false;
            bool canRemove = false;
            std::wstring removeName;
        };
        explicit ShortcutEntry(Fields fields) : m_fields(std::move(fields)) {}

        hstring Command() const { return hstring(m_fields.command); }
        hstring Title() const { return hstring(m_fields.title); }
        hstring Detail() const { return hstring(m_fields.detail); }
        hstring Glyph() const { return hstring(m_fields.glyph); }
        EntryVector Chords() const { return m_fields.chords; }
        hstring AddName() const { return hstring(m_fields.addName); }
        bool CanReset() const noexcept { return m_fields.canReset; }
        bool CanRemove() const noexcept { return m_fields.canRemove; }
        hstring RemoveName() const { return hstring(m_fields.removeName); }

    private:
        Fields m_fields;
    };

    struct PresetEntry : PresetEntryT<PresetEntry>
    {
        struct Fields
        {
            std::wstring name;
            std::wstring title;
            std::wstring removeName;
            AltTabPlus_UI::ShortcutEntry shortcut{nullptr};
            EntryVector layouts{nullptr};
            int layoutIndex = 0;
            EntryVector themes{nullptr};
            int themeIndex      = 0;
            int scopeIndex      = 0;
            int sortIndex       = 0;
            bool currentMonitor = false;
            bool currentDesktop = false;
            bool currentApp     = false;
            std::wstring ruleGroup;
        };
        explicit PresetEntry(Fields fields) : m_fields(std::move(fields)) {}

        hstring Name() const { return hstring(m_fields.name); }
        hstring Title() const { return hstring(m_fields.title); }
        hstring RemoveName() const { return hstring(m_fields.removeName); }
        AltTabPlus_UI::ShortcutEntry Shortcut() const { return m_fields.shortcut; }
        EntryVector Layouts() const { return m_fields.layouts; }
        int32_t LayoutIndex() const noexcept { return m_fields.layoutIndex; }
        EntryVector Themes() const { return m_fields.themes; }
        int32_t ThemeIndex() const noexcept { return m_fields.themeIndex; }
        int32_t ScopeIndex() const noexcept { return m_fields.scopeIndex; }
        int32_t SortIndex() const noexcept { return m_fields.sortIndex; }
        bool CurrentMonitor() const noexcept { return m_fields.currentMonitor; }
        bool CurrentDesktop() const noexcept { return m_fields.currentDesktop; }
        bool CurrentApp() const noexcept { return m_fields.currentApp; }
        hstring RuleGroup() const { return hstring(m_fields.ruleGroup); }

    private:
        Fields m_fields;
    };

    struct WorkspaceEntry : WorkspaceEntryT<WorkspaceEntry>
    {
        struct Fields
        {
            std::wstring name;
            std::wstring title;
            std::wstring detail;
            std::wstring restoreName;
            std::wstring removeName;
            bool canRestore = false;
            AltTabPlus_UI::ShortcutEntry shortcut{nullptr};
        };
        explicit WorkspaceEntry(Fields fields) : m_fields(std::move(fields)) {}

        hstring Name() const { return hstring(m_fields.name); }
        hstring Title() const { return hstring(m_fields.title); }
        hstring Detail() const { return hstring(m_fields.detail); }
        hstring RestoreName() const { return hstring(m_fields.restoreName); }
        hstring RemoveName() const { return hstring(m_fields.removeName); }
        bool CanRestore() const noexcept { return m_fields.canRestore; }
        AltTabPlus_UI::ShortcutEntry Shortcut() const { return m_fields.shortcut; }

    private:
        Fields m_fields;
    };

    // See ShortcutsPage.idl and ShortcutsPage.xaml.
    struct ShortcutsPage : ShortcutsPageT<ShortcutsPage>
    {
        ShortcutsPage() = default;

        void Attach(::AltTabPlus::UI::SettingsHost& host);
        // Shows one part, "main", "all" or "workspaces", and fills it.
        void ShowOnly(std::wstring_view part);
        // Reads the keymap, presets and workspaces again and fills the page.
        void Refresh();

        void OnChangeChord(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddChord(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnResetCommand(Windows::Foundation::IInspectable const& sender,
                            Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRemoveCommand(Windows::Foundation::IInspectable const& sender,
                             Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnFilterText(Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                          Microsoft::UI::Xaml::Controls::AutoSuggestBoxTextChangedEventArgs const&);
        void OnFilterUsed(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddApp(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddPreset(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRemovePreset(Windows::Foundation::IInspectable const& sender,
                            Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPresetName(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPresetGroup(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPresetChoice(Windows::Foundation::IInspectable const& sender,
                            Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnPresetFilter(Windows::Foundation::IInspectable const& sender,
                            Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSaveWorkspace(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnWorkspaceName(Windows::Foundation::IInspectable const& sender,
                             Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRestoreWorkspace(Windows::Foundation::IInspectable const& sender,
                                Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRemoveWorkspace(Windows::Foundation::IInspectable const& sender,
                               Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSaveAsPackage(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        AltTabPlus_UI::ShortcutEntry MakeShortcut(const std::string& command, std::wstring glyph = {}) const;
        // Records a shortcut for `command`: a new one, or in place of `replacing`.
        fire_and_forget RecordShortcut(std::string command,
                                       std::optional<::AltTabPlus::Input::KeyChord> replacing = std::nullopt);
        // Shows the shortcuts that match the search box and "Has a shortcut".
        void Filter();
        void FillAll(const ::AltTabPlus::Customization::Catalog& catalog,
                     const ::AltTabPlus::Customization::PresetsDocument& presets);
        void FillWorkspaces(const ::AltTabPlus::Customization::WorkspacesDocument& workspaces);
        fire_and_forget AddAppShortcut();
        // Saves the keymap, switches to a new "-custom" copy if one was made, and redraws.
        void SaveKeymap();
        // Changes the preset `name` in presets.json as it is now; saves only if that changed it.
        void EditPreset(const std::string& name,
                        const std::function<void(::AltTabPlus::Customization::SwitcherPreset&)>& change);
        // `redraw` for changes that add or remove rows; plain edits keep the controls (and focus).
        void SavePresets(const ::AltTabPlus::Customization::PresetsDocument& document, bool redraw);

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
        std::unique_ptr<::AltTabPlus::Customization::KeymapEditor> m_keymap;
        std::vector<AltTabPlus_UI::ShortcutEntry> m_global, m_whileOpen, m_apps; // before Filter
        // The long lists as they are on show, still being filled.
        std::vector<std::shared_ptr<::AltTabPlus::UI::GradualList>> m_lists;
        std::wstring m_part = L"main";
        std::vector<std::string> m_layouts; // the preset Layout box's items after "As in settings"
        std::vector<std::string> m_themes;  // the preset Theme box's items after "As in settings"
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct ShortcutsPage : ShortcutsPageT<ShortcutsPage, implementation::ShortcutsPage>
    {
    };
}
