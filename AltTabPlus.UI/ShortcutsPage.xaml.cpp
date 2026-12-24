#include "pch.h"

#include "ShortcutsPage.xaml.h"
#if __has_include("ShortcutsPage.g.cpp")
#include "ShortcutsPage.g.cpp"
#endif
#if __has_include("ChordChip.g.cpp")
#include "ChordChip.g.cpp"
#endif
#if __has_include("ShortcutEntry.g.cpp")
#include "ShortcutEntry.g.cpp"
#endif
#if __has_include("PresetEntry.g.cpp")
#include "PresetEntry.g.cpp"
#endif
#if __has_include("WorkspaceEntry.g.cpp")
#include "WorkspaceEntry.g.cpp"
#endif

#include <algorithm>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Engine/WindowActions.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/KeyText.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "FileDialogs.h"
#include "PackageDialogs.h"
#include "SettingsFiles.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using Windows::Foundation::IInspectable;
namespace Customization = ::AltTabPlus::Customization;
namespace Keys          = ::AltTabPlus::Input;
namespace UiLib         = ::AltTabPlus::UI;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        using Customization::PresetScope;
        // In the order of the preset's Lists and Sort boxes (ShortcutsPage.xaml).
        constexpr PresetScope kScopes[] = {PresetScope::WindowsAndTabs, PresetScope::Windows, PresetScope::Tabs,
                                           PresetScope::Apps, PresetScope::Palette};
        constexpr const char* kSorts[]  = {"", "recent", "app", "monitor", "desktop", "title"};

        // The commands most people would change, as the Keyboard & mouse page and Home show them.
        constexpr std::pair<std::string_view, std::string_view> kMainCommands[] = {
            {Keys::CommandIds::Open, "SwitchApps"},
            {Keys::CommandIds::OpenCurrentApp, "TaskView"},
            {Keys::CommandIds::OpenSticky, "Pin"}};

        // "Ctrl+Alt++" → "Ctrl", "Alt", "+".
        std::vector<std::wstring> KeysIn(const std::wstring& chord)
        {
            std::vector<std::wstring> keys{L""};
            for (const wchar_t c : chord)
            {
                if (c == L'+' && !keys.back().empty())
                    keys.emplace_back();
                else
                    keys.back() += c;
            }
            if (keys.back().empty())
                keys.pop_back();
            return keys;
        }

        constexpr std::size_t kFirstRows = 8; // about a window's height

        EntryVector NewList()
        {
            return single_threaded_observable_vector<IInspectable>();
        }

        template <typename T> T EntryOf(IInspectable const& sender)
        {
            return sender.as<FrameworkElement>().DataContext().try_as<T>();
        }

        // `items` after "As in settings", and where `selected` is in them (0 = not set).
        EntryVector Choices(const Customization::Catalog& catalog, Customization::CatalogKind kind,
                            const std::vector<std::string>& items, const std::string& selected, int& index)
        {
            auto list = NewList();
            list.Append(box_value(Tr("settings.presetAsSettings", L"As in settings")));
            index = 0;
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                list.Append(box_value(hstring(ToUtf16(catalog.DisplayName(kind, items[i])))));
                if (items[i] == selected)
                    index = static_cast<int>(i) + 1;
            }
            return list;
        }

        // "notepad.exe, Code" for a workspace's windows: exe names and Store package names.
        std::wstring AppsIn(const Customization::Workspace& workspace)
        {
            std::wstring apps;
            for (const auto& window : workspace.windows)
            {
                std::wstring app = ToUtf16(window.app);
                if (app.find(L'\\') != std::wstring::npos)
                    app = std::filesystem::path(app).filename().wstring(); // an exe path
                else if (const auto family = app.find(L'_'); family != std::wstring::npos)
                    app = app.substr(0, family); // a Store app's id: its package name
                if (apps.find(app) == std::wstring::npos)
                    apps += (apps.empty() ? L"" : L", ") + app;
            }
            return apps;
        }
    }

    void ShortcutsPage::Attach(UiLib::SettingsHost& host)
    {
        m_host = &host;
    }

    void ShortcutsPage::ShowOnly(std::wstring_view part)
    {
        const auto show = [&](const Microsoft::UI::Xaml::UIElement& element, std::wstring_view name)
        {
            element.Visibility(part == name ? Microsoft::UI::Xaml::Visibility::Visible
                                            : Microsoft::UI::Xaml::Visibility::Collapsed);
        };
        show(MainPart(), L"main");
        show(AllPart(), L"all");
        show(WorkspacesPart(), L"workspaces");
        m_part = part;
        Refresh();
    }

    void ShortcutsPage::Refresh()
    {
        if (!m_host)
            return;
        Keys::CommandRegistry commands;
        Keys::RegisterBuiltInCommands(commands);
        const auto presets = UiLib::LoadPresetsFile();
        for (const auto& preset : presets.presets)
            Keys::RegisterPresetCommand(commands, preset.name, preset.displayName);
        const auto workspaces = UiLib::LoadWorkspacesFile();
        for (const auto& workspace : workspaces.workspaces)
            Keys::RegisterWorkspaceCommand(commands, workspace.name, workspace.displayName);
        for (const auto& text : m_host->Editor().Values().GetStringList("windows.positions"))
        {
            if (const auto position = ::AltTabPlus::Engine::ParsePosition(text))
                Keys::RegisterPlaceCommand(commands, position->name);
        }
        const Customization::Catalog catalog(::AltTabPlus::Engine::AppDataFolder());
        m_keymap = std::make_unique<Customization::KeymapEditor>(catalog, commands,
                                                                 m_host->Editor().Values().GetString("input.keymap"));

        KeymapNote().Text(
            m_keymap->IsBuiltIn()
                ? Tr("shortcuts.builtInNote", L"Changing a shortcut makes your own copy of this set.")
                : Format(Tr("shortcuts.userNote", L"Changes are saved to your set “{0}”."),
                         {ToUtf16(catalog.DisplayName(Customization::CatalogKind::Keymap, m_keymap->Name()))}));

        // Only the part on show: a card for every command there is takes a while.
        if (m_part == L"main")
        {
            auto main = NewList();
            for (const auto& [command, icon] : kMainCommands)
                main.Append(MakeShortcut(std::string(command),
                                         std::wstring(1, ::AltTabPlus::Settings::SettingIconGlyph(icon))));
            MainPart().ItemsSource(main);
        }
        else if (m_part == L"all")
        {
            FillAll(catalog, presets);
        }
        else
        {
            FillWorkspaces(workspaces);
        }
    }

    void ShortcutsPage::FillAll(const Customization::Catalog& catalog, const Customization::PresetsDocument& presets)
    {
        const auto& registry = m_keymap->Commands();
        m_global.clear();
        m_whileOpen.clear();
        m_apps.clear();
        for (Keys::CommandIndex i = 0; i < registry.Count(); ++i)
        {
            const auto& info = registry.Info(i);
            if (Keys::AppFocusTarget(info.id) || Keys::PresetTarget(info.id) || Keys::WorkspaceTarget(info.id))
                continue;
            (info.scope == Keys::CommandScope::Global ? m_global : m_whileOpen).push_back(MakeShortcut(info.id));
        }
        for (const auto& command : m_keymap->AppCommands())
            m_apps.push_back(MakeShortcut(command));
        Filter();
        m_layouts       = catalog.Names(Customization::CatalogKind::Layout);
        m_themes        = catalog.Names(Customization::CatalogKind::Theme);
        auto presetList = NewList();
        for (const auto& preset : presets.presets)
        {
            const std::wstring title = ToUtf16(preset.displayName.empty() ? preset.name : preset.displayName);
            PresetEntry::Fields fields{
                .name       = ToUtf16(preset.name),
                .title      = title,
                .removeName = Format(Tr("settings.removePresetNamed", L"Remove {0}"), {title}),
                .shortcut   = MakeShortcut(Keys::PresetCommandId(preset.name)),
            };
            fields.layouts =
                Choices(catalog, Customization::CatalogKind::Layout, m_layouts, preset.layout, fields.layoutIndex);
            fields.themes =
                Choices(catalog, Customization::CatalogKind::Theme, m_themes, preset.theme, fields.themeIndex);
            const auto scope  = std::find(std::begin(kScopes), std::end(kScopes), preset.scope);
            fields.scopeIndex = scope == std::end(kScopes) ? 0 : static_cast<int>(scope - std::begin(kScopes));
            fields.sortIndex  = 0;
            for (int i = 0; i < static_cast<int>(std::size(kSorts)); ++i)
                if (preset.sort == kSorts[i])
                    fields.sortIndex = i;
            fields.currentMonitor = preset.currentMonitor;
            fields.currentDesktop = preset.currentDesktop;
            fields.currentApp     = preset.currentApp;
            fields.ruleGroup      = ToUtf16(preset.ruleGroup);
            presetList.Append(make<PresetEntry>(std::move(fields)));
        }
        PresetList().ItemsSource(presetList);
    }

    void ShortcutsPage::FillWorkspaces(const Customization::WorkspacesDocument& workspaces)
    {
        const bool engine  = m_host->SwitcherEngine() != nullptr;
        auto workspaceList = NewList();
        for (const auto& workspace : workspaces.workspaces)
        {
            const std::wstring title = ToUtf16(workspace.displayName.empty() ? workspace.name : workspace.displayName);
            workspaceList.Append(make<WorkspaceEntry>(WorkspaceEntry::Fields{
                .name        = ToUtf16(workspace.name),
                .title       = title,
                .detail      = Format(Tr("settings.workspaceWindows", L"{0} windows: {1}"),
                                      {std::to_wstring(workspace.windows.size()), AppsIn(workspace)}),
                .restoreName = Format(Tr("settings.restoreWorkspaceNamed", L"Restore {0} now"), {title}),
                .removeName  = Format(Tr("settings.removeWorkspaceNamed", L"Remove the workspace {0}"), {title}),
                .canRestore  = engine,
                .shortcut    = MakeShortcut(Keys::WorkspaceCommandId(workspace.name)),
            }));
        }
        WorkspaceList().ItemsSource(workspaceList);
        SaveWorkspaceButton().IsEnabled(engine);
    }

    AltTabPlus_UI::ShortcutEntry ShortcutsPage::MakeShortcut(const std::string& command, std::wstring glyph) const
    {
        const auto& registry  = m_keymap->Commands();
        const auto index      = registry.Find(command);
        const std::wstring id = ToUtf16(command);
        std::wstring title    = id;
        std::wstring detail;
        if (index)
        {
            const auto& info = registry.Info(*index);
            title            = Tr("command." + info.id + ".name", ToUtf16(info.displayName));
            detail           = Tr("command." + info.id + ".description", ToUtf16(info.description));
        }
        if (detail.ends_with(L'.') && detail.find(L". ") == std::wstring::npos)
            detail.pop_back(); // one line under a name, like the settings'
        const auto app = Keys::AppFocusTarget(command);
        if (app)
            detail = ToUtf16(*app);

        auto chips        = NewList();
        const auto chords = m_keymap->ChordsFor(command);
        for (std::size_t i = 0; i < chords.size(); ++i)
        {
            const std::wstring text = Keys::DisplayChord(chords[i], GetKeyboardLayout(0));
            auto keys               = NewList();
            for (const auto& key : KeysIn(text))
                keys.Append(box_value(hstring(key)));
            chips.Append(make<ChordChip>(ChordChip::Fields{
                .command    = id,
                .index      = static_cast<int>(i),
                .text       = text,
                .keys       = keys,
                .changeName = Format(Tr("shortcuts.changeNamed", L"{1}: {0}, change"), {text, title}),
            }));
        }
        return make<ShortcutEntry>(ShortcutEntry::Fields{
            .command    = id,
            .title      = title,
            .detail     = detail,
            .glyph      = std::move(glyph),
            .chords     = chips,
            .addName    = Format(Tr("shortcuts.addNamed", L"Add a shortcut for {0}"), {title}),
            .canReset   = !app && !m_keymap->IsDefault(command),
            .canRemove  = app.has_value(),
            .removeName = Format(Tr("shortcuts.removeAppNamed", L"Remove the shortcut for {0}"), {title}),
        });
    }

    void ShortcutsPage::SaveKeymap()
    {
        std::string error;
        const auto saved = m_keymap->Save(&error);
        if (!saved)
        {
            m_host->Notify(false, Tr("settings3.theShortcutsCouldnTBe", L"The shortcuts couldn't be saved"),
                           ToUtf16(error));
            return;
        }
        // Switching to the new copy saves settings.json; the app reloads either file by itself.
        if (m_host->Editor().Values().GetString("input.keymap") != *saved)
        {
            m_host->SetSetting("input.keymap", *saved);
            m_host->RedrawPage(); // the page's list of sets has a new one
        }
        else
        {
            Refresh();
        }
    }

    void ShortcutsPage::OnChangeChord(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto chip = EntryOf<AltTabPlus_UI::ChordChip>(sender);
        if (!chip || !m_keymap)
            return;
        const std::string command = ToUtf8(chip.Command());
        const auto chords         = m_keymap->ChordsFor(command);
        if (chip.Index() < 0 || static_cast<std::size_t>(chip.Index()) >= chords.size())
            return;
        RecordShortcut(command, chords[static_cast<std::size_t>(chip.Index())]);
    }

    void ShortcutsPage::OnAddChord(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto entry = EntryOf<AltTabPlus_UI::ShortcutEntry>(sender))
            RecordShortcut(ToUtf8(entry.Command()));
    }

    void ShortcutsPage::OnResetCommand(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto entry = EntryOf<AltTabPlus_UI::ShortcutEntry>(sender); entry && m_keymap)
        {
            m_keymap->ResetCommand(ToUtf8(entry.Command()));
            SaveKeymap();
        }
    }

    void ShortcutsPage::OnRemoveCommand(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto entry = EntryOf<AltTabPlus_UI::ShortcutEntry>(sender); entry && m_keymap)
        {
            m_keymap->RemoveCommand(ToUtf8(entry.Command()));
            SaveKeymap();
        }
    }

    void ShortcutsPage::OnFilterText(AutoSuggestBox const&, AutoSuggestBoxTextChangedEventArgs const&)
    {
        Filter();
    }

    void ShortcutsPage::OnFilterUsed(IInspectable const&, RoutedEventArgs const&)
    {
        Filter();
    }

    void ShortcutsPage::Filter()
    {
        const auto lower = [](std::wstring text)
        {
            for (auto& c : text)
                c = static_cast<wchar_t>(towlower(c));
            return text;
        };
        const std::wstring query = lower(std::wstring(FilterBox().Text()));
        const bool used          = UsedBox().IsChecked() && UsedBox().IsChecked().Value();
        const auto matches       = [&](const AltTabPlus_UI::ShortcutEntry& entry)
        {
            if (used && entry.Chords().Size() == 0)
                return false;
            std::wstring text = std::wstring(entry.Title()) + L" " + std::wstring(entry.Detail());
            for (const auto& chord : entry.Chords())
                text += L" " + std::wstring(chord.as<AltTabPlus_UI::ChordChip>().Text());
            return lower(text).find(query) != std::wstring::npos;
        };
        const bool all = query.empty() && !used;
        bool any       = false;
        // A part with nothing left goes away, heading and all; Apps stays while nothing is asked
        // for, so an app can be added.
        const auto fill = [&](const std::vector<AltTabPlus_UI::ShortcutEntry>& entries, ItemsControl const& list,
                              UIElement const& part)
        {
            std::vector<IInspectable> shown;
            for (const auto& entry : entries)
            {
                if (matches(entry))
                    shown.push_back(entry);
            }
            any |= !shown.empty();
            part.Visibility(all || !shown.empty() ? Visibility::Visible : Visibility::Collapsed);
            // The lists under the first one start below the window's edge.
            m_lists.push_back(UiLib::GradualList::Show(list, std::move(shown), m_lists.empty() ? kFirstRows : 1));
        };
        m_lists.clear();
        fill(m_global, GlobalList(), GlobalPart());
        fill(m_whileOpen, WhileOpenList(), WhileOpenPart());
        fill(m_apps, AppList(), AppsPart());
        PresetsPart().Visibility(all ? Visibility::Visible : Visibility::Collapsed);
        NothingFound().Visibility(all || any ? Visibility::Collapsed : Visibility::Visible);
    }

    fire_and_forget ShortcutsPage::RecordShortcut(std::string command, std::optional<Keys::KeyChord> replacing)
    {
        if (!m_host || !m_keymap)
            co_return;
        auto strong = get_strong();
        AltTabPlus_UI::RecordDialog dialog;
        dialog.XamlRoot(m_host->Root());
        auto* recorder = get_self<RecordDialog>(dialog);
        recorder->Start(m_host->SwitcherEngine(), *m_keymap, command, replacing.has_value());
        const auto result = co_await dialog.ShowAsync();
        recorder->Stop();
        if (!m_keymap)
            co_return;
        const auto chord = recorder->Result(result);
        if (replacing && result == ContentDialogResult::Secondary)
        {
            m_keymap->Remove(*replacing, command);
            SaveKeymap();
        }
        else if (chord && !(replacing && *chord == *replacing))
        {
            if (replacing)
                m_keymap->Remove(*replacing, command);
            m_keymap->Add(*chord, command);
            SaveKeymap();
        }
    }

    void ShortcutsPage::OnAddApp(IInspectable const&, RoutedEventArgs const&)
    {
        AddAppShortcut();
    }

    // Pick a program, then record its shortcut. (Store apps can be added in the keymap file as
    // "app.focus:<AppUserModelID>".)
    fire_and_forget ShortcutsPage::AddAppShortcut()
    {
        auto strong = get_strong();
        const auto exe =
            UiLib::PickOpenFile(m_host->Hwnd(), Tr("settings3.chooseTheAppForThe", L"Choose the app for the shortcut"),
                                {{Tr("settings3.programs", L"Programs"), L"*.exe"}});
        if (!exe || !m_keymap)
            co_return;
        RecordShortcut(Keys::AppFocusId(ToUtf8(exe->wstring())));
    }

    // ---- Presets ------------------------------------------------------------------------------

    void ShortcutsPage::SavePresets(const Customization::PresetsDocument& document, bool redraw)
    {
        std::string error;
        if (!UiLib::SavePresetsFile(document, &error))
        {
            m_host->Notify(false, Tr("settings.presetsNotSaved", L"Your switchers couldn't be saved"), ToUtf16(error));
            return;
        }
        if (redraw)
            m_host->RedrawPage();
    }

    // Controls raise their change events while the template first fills them; those don't change
    // the file, so nothing is written.
    void ShortcutsPage::EditPreset(const std::string& name,
                                   const std::function<void(Customization::SwitcherPreset&)>& change)
    {
        auto document = UiLib::LoadPresetsFile();
        bool changed  = false;
        for (auto& preset : document.presets)
        {
            if (preset.name != name)
                continue;
            const auto before = preset;
            change(preset);
            changed |= !(preset == before);
        }
        if (changed)
            SavePresets(document, false);
    }

    void ShortcutsPage::OnAddPreset(IInspectable const&, RoutedEventArgs const&)
    {
        auto document = UiLib::LoadPresetsFile();
        Customization::SwitcherPreset preset;
        int n = static_cast<int>(document.presets.size()) + 1;
        do
            preset.name = "preset-" + std::to_string(n++);
        while (document.Find(preset.name));
        preset.displayName = ToUtf8(Format(Tr("settings.presetN", L"Switcher {0}"), {std::to_wstring(n - 1)}));
        document.presets.push_back(std::move(preset));
        SavePresets(document, true);
    }

    void ShortcutsPage::OnRemovePreset(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto entry = EntryOf<AltTabPlus_UI::PresetEntry>(sender);
        if (!entry || !m_keymap)
            return;
        const std::string name = ToUtf8(entry.Name());
        auto document          = UiLib::LoadPresetsFile();
        std::erase_if(document.presets, [&](const auto& preset) { return preset.name == name; });
        // Its shortcut goes with it.
        m_keymap->RemoveCommand(Keys::PresetCommandId(name));
        std::string ignored;
        m_keymap->Save(&ignored);
        SavePresets(document, true);
    }

    void ShortcutsPage::OnPresetName(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto entry = EntryOf<AltTabPlus_UI::PresetEntry>(sender))
        {
            const auto text = ToUtf8(sender.as<TextBox>().Text());
            EditPreset(ToUtf8(entry.Name()), [&](Customization::SwitcherPreset& preset) { preset.displayName = text; });
        }
    }

    void ShortcutsPage::OnPresetGroup(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto entry = EntryOf<AltTabPlus_UI::PresetEntry>(sender))
        {
            const auto text = ToUtf8(sender.as<TextBox>().Text());
            EditPreset(ToUtf8(entry.Name()), [&](Customization::SwitcherPreset& preset) { preset.ruleGroup = text; });
        }
    }

    void ShortcutsPage::OnPresetChoice(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto entry = EntryOf<AltTabPlus_UI::PresetEntry>(sender);
        const auto box   = sender.as<ComboBox>();
        const int at     = box.SelectedIndex();
        if (!entry || at < 0)
            return;
        const auto field = unbox_value_or<hstring>(box.Tag(), L"");
        // Index 0 of the Layout and Theme boxes is "As in settings": no value.
        const auto named = [at](const std::vector<std::string>& items)
        { return at == 0 || at > static_cast<int>(items.size()) ? std::string() : items[at - 1]; };
        EditPreset(ToUtf8(entry.Name()),
                   [&](Customization::SwitcherPreset& preset)
                   {
                       if (field == L"layout")
                           preset.layout = named(m_layouts);
                       else if (field == L"theme")
                           preset.theme = named(m_themes);
                       else if (field == L"scope" && at < static_cast<int>(std::size(kScopes)))
                           preset.scope = kScopes[at];
                       else if (field == L"sort" && at < static_cast<int>(std::size(kSorts)))
                           preset.sort = kSorts[at];
                   });
    }

    void ShortcutsPage::OnPresetFilter(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto entry = EntryOf<AltTabPlus_UI::PresetEntry>(sender);
        if (!entry)
            return;
        const auto box   = sender.as<CheckBox>();
        const bool on    = box.IsChecked().Value();
        const auto field = unbox_value_or<hstring>(box.Tag(), L"");
        EditPreset(ToUtf8(entry.Name()),
                   [&](Customization::SwitcherPreset& preset)
                   {
                       if (field == L"monitor")
                           preset.currentMonitor = on;
                       else if (field == L"desktop")
                           preset.currentDesktop = on;
                       else if (field == L"app")
                           preset.currentApp = on;
                   });
    }

    // ---- Workspaces ---------------------------------------------------------------------------

    void ShortcutsPage::OnSaveWorkspace(IInspectable const&, RoutedEventArgs const&)
    {
        auto* const engine = m_host->SwitcherEngine();
        if (!engine)
            return;
        SaveWorkspaceButton().IsEnabled(false);
        // Redraw once the engine has written the file, if this page is still showing.
        engine->SaveWorkspace(
            [weak = get_weak(), queue = DispatcherQueue()]
            {
                queue.TryEnqueue(
                    [weak]
                    {
                        if (auto self = weak.get(); self && self->XamlRoot() && self->m_host)
                            self->m_host->RedrawPage();
                    });
            });
    }

    void ShortcutsPage::OnWorkspaceName(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto entry = EntryOf<AltTabPlus_UI::WorkspaceEntry>(sender);
        if (!entry)
            return;
        const std::string name = ToUtf8(entry.Name());
        const auto text        = ToUtf8(sender.as<TextBox>().Text());
        auto document          = UiLib::LoadWorkspacesFile();
        bool changed           = false;
        for (auto& workspace : document.workspaces)
        {
            if (workspace.name == name && workspace.displayName != text)
            {
                workspace.displayName = text;
                changed               = true;
            }
        }
        std::string error;
        if (changed && !UiLib::SaveWorkspacesFile(document, &error))
            m_host->Notify(false, Tr("settings.workspacesNotSaved", L"The workspaces couldn't be saved"),
                           ToUtf16(error));
    }

    void ShortcutsPage::OnRestoreWorkspace(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto entry = EntryOf<AltTabPlus_UI::WorkspaceEntry>(sender))
        {
            if (auto* const engine = m_host->SwitcherEngine())
                engine->RestoreWorkspace(ToUtf8(entry.Name()));
        }
    }

    void ShortcutsPage::OnRemoveWorkspace(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto entry = EntryOf<AltTabPlus_UI::WorkspaceEntry>(sender);
        if (!entry || !m_keymap)
            return;
        const std::string name = ToUtf8(entry.Name());
        auto document          = UiLib::LoadWorkspacesFile();
        std::erase_if(document.workspaces, [&](const auto& workspace) { return workspace.name == name; });
        // Its shortcut goes with it.
        m_keymap->RemoveCommand(Keys::WorkspaceCommandId(name));
        std::string ignored;
        m_keymap->Save(&ignored);
        std::string error;
        if (!UiLib::SaveWorkspacesFile(document, &error))
        {
            m_host->Notify(false, Tr("settings.workspacesNotSaved", L"The workspaces couldn't be saved"),
                           ToUtf16(error));
            return;
        }
        m_host->RedrawPage();
    }

    // Your own keymap, ticked (a built-in one is on every PC already).
    void ShortcutsPage::OnSaveAsPackage(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_keymap)
            return;
        UiLib::PackageSelection selection;
        if (!m_keymap->IsBuiltIn())
            selection.keymaps.push_back(m_keymap->Name());
        UiLib::SaveAsPackage(m_host->Root(), m_host->Hwnd(), selection,
                             [host = m_host](bool ok, const std::wstring& title, const std::wstring& message)
                             { host->Notify(ok, title, message); });
    }
}
