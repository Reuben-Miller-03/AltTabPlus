#include "pch.h"

#include "SettingsWindow.h"

#include <shellapi.h>

#include <cmath>
#include <fstream>
#include <limits>
#include <set>

#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Version.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Customization/Profiles.h"
#include "AltTabPlus.Customization/Rules.h"
#include "AltTabPlus.Customization/Schemas.h"
#include "AltTabPlus.Engine/Appearance.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/Backup.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Engine/Startup.h"
#include "AltTabPlus.Input/HidDevice.h"
#include "AppListEditor.xaml.h"
#include "BackupPage.xaml.h"
#include "DiagnosticsPage.xaml.h"
#include "DocumentEditorPage.xaml.h"
#include "ElementSnapshot.h"
#include "GalleryPage.xaml.h"
#include "DesignerView.xaml.h"
#include "HomeHeader.xaml.h"
#include "LookPicker.xaml.h"
#include "PositionsPage.xaml.h"
#include "ProfilesPage.xaml.h"
#include "RulesPage.xaml.h"
#include "SettingItem.h"
#include "SettingsFiles.h"
#include "SettingsShell.xaml.h"
#include "SettingsUi.h"
#include "ShortcutsPage.xaml.h"
#include "SwitcherPreview.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
namespace Settings = ::AltTabPlus::Settings;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;

namespace AltTabPlus::UI
{
    using Item    = winrt::AltTabPlus_UI::implementation::SettingItem;
    using ItemPtr = winrt::com_ptr<Item>;

    // The window (SettingsShell.xaml) and the parts of it the controller uses.
    struct SettingsWindow::Ui
    {
        winrt::AltTabPlus_UI::SettingsShell window{nullptr};
        winrt::AltTabPlus_UI::implementation::SettingsShell* shell = nullptr; // named elements
        NavigationView nav{nullptr};
        StackPanel rows{nullptr}; // PageExtras: sections kept between visits, under the cards
        ScrollViewer scroller{nullptr};
        BreadcrumbBar title{nullptr};
        InfoBar error{nullptr};
        Microsoft::UI::Dispatching::DispatcherQueueTimer toastTimer{nullptr}; // hides "Saved"

        // A card on the page shown, and the card it's inside, if any.
        struct Card
        {
            ItemPtr item;
            ItemPtr owner;
            bool advanced = false; // under More options
        };
        std::vector<Card> cards;
        // A control of its own among the cards (the theme tiles, a list of apps): the setting it
        // edits, and how it follows a change.
        struct Part
        {
            std::string key;
            FrameworkElement element{nullptr};
            std::function<void()> refresh;
        };
        std::vector<Part> parts;
        std::shared_ptr<GradualList> list; // the page's cards, still being added below the first ones

        int32_t animatedPage = 0; // the page the last entrance animation was for
        // Kept while the window is open: the last window check, the gallery's pictures.
        winrt::AltTabPlus_UI::DiagnosticsPage diagnosticsPage{nullptr};
        winrt::AltTabPlus_UI::GalleryPage galleryPage{nullptr};
        // Customise this look > Card: kept while you visit other pages, so its work and undo survive.
        winrt::AltTabPlus_UI::DesignerView designer{nullptr};
        std::string designerLayout;
        bool closing = false; // the user answered the designer's save prompt
    };

    namespace
    {
        constexpr int32_t kHomeTag = -1; // the Home item in the menu; the others are page indexes
        // Sub-pages the window fills in itself (CoreSettings.cpp declares them).
        constexpr std::string_view kCustomise    = "Customise this look";
        constexpr std::string_view kMoreLooks    = "More themes and layouts";
        constexpr std::string_view kAllShortcuts = "All shortcuts";
        constexpr std::string_view kDiagnostics  = "Diagnostics";
        constexpr std::string_view kAdvanced     = "Advanced";
        constexpr std::size_t kFirstCards        = 7;
        constexpr int kCardTab                   = 2; // of Customise this look: colours, layout, card
        // The designer needs room for its three columns: the window grows to this (DIPs) when it opens.
        constexpr double kDesignerMinWidth  = 1280;
        constexpr double kDesignerMinHeight = 820;

        // Each page's menu icon (Segoe Fluent Icons).
        wchar_t GlyphOf(const std::string& title)
        {
            static const std::map<std::string, wchar_t> glyphs = {
                {"Switching", L'\uE8AB'},     {"Appearance", L'\uE790'},   {"Keyboard & mouse", L'\uE765'},
                {"Search & tabs", L'\uE721'}, {"Apps & games", L'\uE71D'}, {"Profiles", L'\uE77B'},
                {"System", L'\uE770'},
            };
            const auto found = glyphs.find(title);
            return found == glyphs.end() ? L'\uE713' : found->second;
        }

        std::wstring PageTitleOf(const Settings::SettingsPage& page)
        {
            return Tr("page." + page.title, ToUtf16(page.title));
        }
        std::wstring SubpageTitle(const Settings::SettingsPage& page, const Settings::SettingsPage& subpage)
        {
            return Tr("page." + page.title + "." + subpage.title, ToUtf16(subpage.title));
        }
        std::wstring SubpageDetail(const Settings::SettingsPage& page, const Settings::SettingsPage& subpage)
        {
            return Tr("page." + page.title + "." + subpage.title + ".description", ToUtf16(subpage.description));
        }
        std::wstring NameOf(const Settings::SettingDefinition& definition)
        {
            return Tr("setting." + definition.key + ".name", ToUtf16(definition.displayName));
        }
        std::wstring IconOf(std::string_view name)
        {
            const wchar_t glyph = Settings::SettingIconGlyph(name);
            return glyph ? std::wstring(1, glyph) : std::wstring();
        }

        // Somewhere search can go that isn't a setting: "Appearance > Customise this look".
        struct Place
        {
            std::wstring label;
            std::wstring words; // what finds it, lower case
            std::size_t page = 0;
            std::optional<std::size_t> subpage;
        };
        std::wstring Lower(std::wstring text)
        {
            for (auto& c : text)
                c = static_cast<wchar_t>(towlower(c));
            return text;
        }
        // The sub-pages, and the parts of pages the window builds itself, that have every word of
        // `query`.
        std::vector<Place> MatchingPlaces(const std::vector<Settings::SettingsPage>& pages, const std::wstring& query)
        {
            std::vector<std::wstring> words;
            std::wstring word;
            for (const wchar_t c : Lower(query) + L" ")
            {
                if (!iswspace(c))
                    word.push_back(c);
                else if (!word.empty())
                    words.push_back(std::exchange(word, {}));
            }
            std::vector<Place> found;
            if (words.empty())
                return found;
            const auto consider = [&](std::size_t page, std::optional<std::size_t> subpage, const std::wstring& name,
                                      const std::wstring& detail)
            {
                Place place{PageTitleOf(pages[page]) + L" > " + name, Lower(name + L" " + detail), page, subpage};
                if (std::all_of(
                        words.begin(), words.end(), [&](const std::wstring& w)
                        { return place.words.find(w) != std::wstring::npos || Lower(place.label) == Lower(query); }))
                    found.push_back(std::move(place));
            };
            const std::vector<std::tuple<std::string, std::wstring, std::wstring>> built = {
                {"Profiles", Tr("section.workspaces", L"Workspaces"),
                 Tr("find.workspaces", L"save restore put back open windows")},
                {"Apps & games", Tr("section.appRules", L"Rules for apps"),
                 Tr("find.appRules", L"per-app hide pin exclude rename windows")},
                {"System", Tr("settings.startWithWindows", L"Start with Windows"),
                 Tr("find.startup", L"startup sign in run administrator rights")},
                {"System", Tr("section.backup", L"Backup and restore"),
                 Tr("find.backup", L"back up export import settings folder onedrive sync")},
                {"System", Tr("settings.aboutApp", L"About AltTab+"),
                 Tr("find.about", L"version release notes feedback privacy licence")},
            };
            for (std::size_t i = 0; i < pages.size(); ++i)
            {
                for (std::size_t j = 0; j < pages[i].subpages.size(); ++j)
                    consider(i, j, SubpageTitle(pages[i], pages[i].subpages[j]),
                             SubpageDetail(pages[i], pages[i].subpages[j]));
                for (const auto& [page, name, detail] : built)
                {
                    if (page == pages[i].title)
                        consider(i, std::nullopt, name, detail);
                }
            }
            return found;
        }

        // How an app's tabs are going, in a word or two; `problem` explains when something is wrong.
        std::wstring TabStateText(const Integrations::TabSourceStatus& status, std::wstring& problem)
        {
            using Integrations::TabSourceState;
            switch (status.state)
            {
            case TabSourceState::Working: return Tr("tabs.working", L"Working");
            case TabSourceState::NotReadYet:
                return status.info.id == "extension" ? Tr("tabs.noExtension", L"No browser connected") : std::wstring();
            case TabSourceState::NeedsNewerVersion:
                problem = Format(Tr("tabs.needsVersion", L"Needs version {0} or newer"),
                                 {std::to_wstring(status.info.minimumVersion)});
                return Tr("tabs.tooOld", L"Too old");
            case TabSourceState::Disabled:
            case TabSourceState::Failed:
                problem =
                    Tr("tabs.failedDetail", L"Its tabs couldn't be read. Diagnostics can make a report about it.");
                return Tr("tabs.failed", L"Not working");
            default: return {};
            }
        }

        // What the PC and other apps have to say about a setting: how reading an app's tabs is going,
        // or that there's no touchpad to swipe on.
        void AddLiveState(const Engine::EngineCore* engine, const Settings::SettingDefinition& definition,
                          Item::Options& options)
        {
            if (definition.key.starts_with("tabs.") && engine)
            {
                for (const auto& status : engine->TabStatus())
                {
                    if ("tabs." + status.info.id != definition.key)
                        continue;
                    std::wstring problem;
                    options.status = TabStateText(status, problem);
                    if (!problem.empty())
                        options.description = problem;
                }
            }
            using Kind = Input::HidDevice::Kind;
            static const std::map<std::string, std::tuple<Kind, const char*, const wchar_t*>> needs = {
                {"gestures.touchpad", {Kind::Touchpad, "hardware.touchpad", L"This PC has no precision touchpad"}},
                {"gestures.touchScreen", {Kind::TouchScreen, "hardware.touchScreen", L"This PC has no touch screen"}},
                {"gestures.controller", {Kind::Gamepad, "hardware.controller", L"No controller is connected"}},
            };
            if (const auto need = needs.find(definition.key);
                need != needs.end() && !Input::HidDevice::IsConnected(std::get<0>(need->second)))
            {
                options.description = Tr(std::get<1>(need->second), std::get<2>(need->second));
                options.missing     = true;
            }
        }

        // What the app is: "Installed; runs as administrator".
        std::wstring KindSentence()
        {
            const bool elevated = Common::IsElevated();
            switch (Common::InstallKindOf(Engine::CurrentExecutable().parent_path()))
            {
            case Common::InstallKind::Installed:
                return elevated ? Tr("about.installedAdmin", L"Installed; runs as administrator")
                                : Tr("about.installed", L"Installed; runs without administrator rights, because this "
                                                        L"account doesn't have them");
            case Common::InstallKind::Portable:
                return elevated ? Tr("about.portableAdmin", L"Portable; running as administrator")
                                : Tr("about.portable", L"Portable; everything stays in its own folder");
            default: return Tr("about.loose", L"Development build");
            }
        }

        // The window's size and place, remembered per monitor.
        std::filesystem::path PlacementPath()
        {
            return Engine::LocalDataFolder() / L"settings-window.json";
        }
        std::wstring MonitorKey(HMONITOR monitor)
        {
            const auto names = WindowModel::MonitorNames(monitor);
            if (!names.empty())
                return names.back(); // the device path is unique per monitor
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            GetMonitorInfoW(monitor, &info);
            return info.szDevice;
        }
    }

    SettingsWindow::SettingsWindow(Engine::EngineCore* engine, std::function<void()> settingsFolderChanged)
        : m_folderChanged(std::move(settingsFolderChanged)), m_engine(engine)
    {
        Settings::RegisterCoreSettings(m_registry);
    }

    SettingsWindow::~SettingsWindow()
    {
        if (m_ui && m_ui->window)
        {
            // The app is quitting: don't stop to ask about unsaved designer work.
            m_ui->closing = true;
            m_ui->window.Close();
        }
    }

    void SettingsWindow::LoadEditor()
    {
        Settings::ConfigFile::Options options;
        options.path     = Engine::AppDataFolder() / L"settings.json";
        options.validate = [this](const Settings::Json& document) { return m_registry.Validate(document); };
        m_editor.reset();
        m_file   = std::make_unique<Settings::ConfigFile>(options);
        m_editor = std::make_unique<Settings::SettingsEditor>(m_registry, *m_file);
    }

    void SettingsWindow::Show()
    {
        try
        {
            if (!m_ui || !m_ui->window)
            {
                LoadEditor();
                Build();
            }
            m_ui->window.Activate();
        }
        catch (const std::exception& error)
        {
            ATP_LOG_ERROR("Settings window failed: {}", error.what());
            m_ui.reset();
        }
        catch (const hresult_error& error)
        {
            ATP_LOG_ERROR("Settings window failed: {} (0x{:08X})", ToUtf8(error.message()),
                          static_cast<std::uint32_t>(error.code()));
            m_ui.reset();
        }
    }

    winrt::Windows::Foundation::IAsyncAction SettingsWindow::SnapshotPagesAsync(std::filesystem::path folder, int width,
                                                                                std::wstring theme)
    {
        Show();
        if (!m_ui)
            co_return;
        auto queue         = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        HWND hwnd          = Hwnd();
        const double scale = GetDpiForWindow(hwnd) / 96.0;
        m_ui->window.AppWindow().Resize({static_cast<int32_t>(width * scale), static_cast<int32_t>(900 * scale)});
        if (auto root = m_ui->window.Content().try_as<FrameworkElement>(); root && !theme.empty())
        {
            root.RequestedTheme(theme == L"dark" ? ElementTheme::Dark : ElementTheme::Light);
            // Mica isn't in the capture: paint the page colour behind it.
            const Media::SolidColorBrush page(theme == L"dark" ? Windows::UI::Color{255, 32, 32, 32}
                                                               : Windows::UI::Color{255, 243, 243, 243});
            if (auto control = root.try_as<Controls::Control>())
                control.Background(page);
            else if (auto panel = root.try_as<Controls::Panel>())
                panel.Background(page);
        }
        std::error_code ignored;
        std::filesystem::create_directories(folder, ignored);
        std::wstring report;
        const auto capture = [&](const std::wstring& name) -> winrt::Windows::Foundation::IAsyncAction
        {
            co_await winrt::resume_after(std::chrono::milliseconds(500));
            co_await wil::resume_foreground(queue);
            if (!m_ui)
                co_return;
            co_await SaveElementPngAsync(m_ui->window.Content(), (folder / (name + L".png")).wstring());
            for (const auto& control : UnnamedControls(m_ui->window.Content()))
                report += name + L": " + control + L"\n";
        };
        const auto slug = [](const std::string& text)
        {
            std::wstring name = ToUtf16(text);
            for (auto& c : name)
            {
                if (!iswalnum(c))
                    c = L'-';
            }
            return name;
        };
        const auto endOfPage = [&](const std::wstring& name) -> winrt::Windows::Foundation::IAsyncAction
        {
            // Long pages: the end too, so sections at the bottom get looked at.
            if (m_ui && m_ui->scroller.Visibility() == Visibility::Visible && m_ui->scroller.ScrollableHeight() > 0)
            {
                m_ui->scroller.ChangeView(nullptr, m_ui->scroller.ScrollableHeight(), nullptr, true);
                co_await capture(name + L"-end");
            }
        };
        ShowHome();
        co_await capture(L"00-Home");
        co_await endOfPage(L"00-Home");
        // Every page, then each of its sub-pages ("04-Search---tabs--…"; -1 = the page itself).
        for (std::size_t i = 0; m_ui && i < m_pages.size(); ++i)
        {
            for (std::ptrdiff_t j = -1; m_ui && j < static_cast<std::ptrdiff_t>(m_pages[i].subpages.size()); ++j)
            {
                std::optional<std::size_t> subpage;
                if (j >= 0)
                    subpage = static_cast<std::size_t>(j);
                m_customiseTab = 0;
                ShowPage(i, subpage);
                wchar_t number[8];
                swprintf_s(number, L"%02zu-", i + 1);
                std::wstring name = number + slug(m_pages[i].title);
                if (subpage)
                    name += L"--" + slug(m_pages[i].subpages[*subpage].title);
                if (OnSubpage(kMoreLooks)) // as it settles: with the list, or the error when offline
                    co_await winrt::get_self<winrt::AltTabPlus_UI::implementation::GalleryPage>(m_ui->galleryPage)
                        ->LoadAsync();
                if (OnSubpage(kCustomise))
                {
                    // The card tab grows the window: --designer-snapshot takes that one.
                    co_await capture(name + L"-Colours");
                    m_customiseTab = 1;
                    ShowPage(i, subpage);
                }
                co_await capture(name);
                if (!m_ui)
                    break;
                co_await endOfPage(name);
                // Once more with everything that opens open, so what's inside is looked at (and
                // name-checked) too.
                if (!m_ui)
                    break;
                bool opened = false;
                for (const auto& card : m_ui->cards)
                {
                    if (card.item->Children())
                    {
                        card.item->IsExpanded(true);
                        opened = true;
                    }
                }
                if (m_ui->shell->MoreOptions().Visibility() == Visibility::Visible)
                {
                    m_ui->shell->MoreOptions().IsExpanded(true);
                    opened = true;
                }
                if (opened)
                {
                    m_ui->scroller.ChangeView(nullptr, 0.0, nullptr, true);
                    co_await capture(name + L"-open");
                    co_await endOfPage(name + L"-open");
                }
            }
        }
        if (m_ui)
        {
            ShowHome();
            m_ui->shell->SavedToast().Visibility(Visibility::Visible); // as after a change
            co_await capture(L"94-Saved");
            if (m_ui)
                HideSaved();
        }
        std::ofstream(folder / L"names.txt", std::ios::binary)
            << ToUtf8(report.empty() ? L"Every control has a name.\n" : report);
    }

    void SettingsWindow::Build()
    {
        m_ui        = std::make_unique<Ui>();
        auto& ui    = *m_ui;
        ui.window   = winrt::AltTabPlus_UI::SettingsShell();
        ui.shell    = winrt::get_self<winrt::AltTabPlus_UI::implementation::SettingsShell>(ui.window);
        auto& shell = *ui.shell;
        ::AltTabPlus::UI::ApplyLanguage(ui.window.Content().as<FrameworkElement>());
        ui.nav      = shell.Nav();
        ui.rows     = shell.PageExtras();
        ui.scroller = shell.Scroller();
        ui.title    = shell.PageTitle();
        ui.error    = shell.ErrorBar();
        // The first crumb on a sub-page is the page it's in; the last one is where you are.
        ui.title.ItemClicked(
            [this](auto&&, BreadcrumbBarItemClickedEventArgs const& args)
            {
                if (args.Index() == 0)
                    GoUp();
            });
        BuildTitleBar();
        for (const auto key : {Windows::System::VirtualKey::Left, Windows::System::VirtualKey::GoBack})
        {
            Microsoft::UI::Xaml::Input::KeyboardAccelerator back;
            back.Key(key);
            if (key == Windows::System::VirtualKey::Left)
                back.Modifiers(Windows::System::VirtualKeyModifiers::Menu);
            back.Invoked([this](auto&&, Microsoft::UI::Xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args)
                         { args.Handled(GoUp()); });
            ui.nav.KeyboardAccelerators().Append(back);
        }
        // The mouse's back button, wherever the pointer is (handled events too: a card under it
        // may have taken the press).
        ui.nav.AddHandler(UIElement::PointerPressedEvent(),
                          box_value(Microsoft::UI::Xaml::Input::PointerEventHandler(
                              [this](auto&&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args)
                              {
                                  if (args.GetCurrentPoint(nullptr).Properties().IsXButton1Pressed() && GoUp())
                                      args.Handled(true);
                              })),
                          true);
        ui.window.Title(Tr("settings2.alttabplusSettings", L"AltTab+ Settings"));
        ui.window.Closed(
            [this](auto&&, auto&&)
            {
                SavePlacement();
                m_ui.reset();
            });

        // Size it for the monitor's scaling (AppWindow sizes are physical pixels).
        const double scale = GetDpiForWindow(Hwnd()) / 96.0;
        ui.window.AppWindow().Resize({static_cast<int32_t>(980 * scale), static_cast<int32_t>(720 * scale)});
        RestorePlacement();

        // Search across every setting; Ctrl+F gets there from anywhere in the window.
        auto search = shell.Search();
        shell.FindAccelerator().Invoked(
            [search](auto&&, Microsoft::UI::Xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args)
            {
                search.Focus(FocusState::Keyboard);
                args.Handled(true);
            });
        search.TextChanged(
            [this](AutoSuggestBox const& box, AutoSuggestBoxTextChangedEventArgs const& args)
            {
                if (args.Reason() != AutoSuggestionBoxTextChangeReason::UserInput)
                    return;
                auto items = single_threaded_observable_vector<Windows::Foundation::IInspectable>();
                // Settings, then pages and parts of pages ("Profiles > Workspaces").
                std::set<std::wstring> names;
                for (const auto* definition : Settings::SearchSettings(m_registry, ToUtf8(box.Text())))
                {
                    if (names.insert(NameOf(*definition)).second)
                        items.Append(box_value(hstring(NameOf(*definition))));
                }
                for (const auto& place : MatchingPlaces(m_pages, std::wstring(box.Text())))
                    items.Append(box_value(hstring(place.label)));
                box.ItemsSource(items);
            });
        // An exact name (a chosen suggestion) wins; otherwise the first match.
        const auto go = [this](const std::wstring& text)
        {
            const auto places = MatchingPlaces(m_pages, text);
            for (const auto& place : places)
            {
                if (place.label == text)
                {
                    ShowPage(place.page, place.subpage);
                    return;
                }
            }
            const auto results                      = Settings::SearchSettings(m_registry, ToUtf8(text));
            const Settings::SettingDefinition* pick = results.empty() ? nullptr : results.front();
            for (const auto& definition : m_registry.All()) // a translated name isn't what search reads
            {
                if (NameOf(definition) == text)
                {
                    pick = &definition;
                    break;
                }
            }
            if (pick)
                ShowSetting(pick->key);
            else if (!places.empty())
                ShowPage(places.front().page, places.front().subpage);
        };
        search.SuggestionChosen([go](auto&&, AutoSuggestBoxSuggestionChosenEventArgs const& args)
                                { go(std::wstring(unbox_value<hstring>(args.SelectedItem()))); });
        search.QuerySubmitted(
            [go](auto&&, AutoSuggestBoxQuerySubmittedEventArgs const& args)
            {
                if (args.ChosenSuggestion())
                    go(std::wstring(unbox_value<hstring>(args.ChosenSuggestion())));
                else
                    go(std::wstring(args.QueryText()));
            });
        ui.nav.SelectionChanged(
            [this](auto&&, NavigationViewSelectionChangedEventArgs const& args)
            {
                auto item = args.SelectedItem().try_as<NavigationViewItem>();
                if (!item || m_building)
                    return;
                const int32_t tag = unbox_value<int32_t>(item.Tag());
                if (tag == kHomeTag)
                    ShowHome();
                else
                    ShowPage(static_cast<std::size_t>(tag));
            });
        // The page's own nav item, chosen again from one of its sub-pages: back to the page.
        ui.nav.ItemInvoked(
            [this](auto&&, NavigationViewItemInvokedEventArgs const& args)
            {
                const auto item = args.InvokedItemContainer().try_as<NavigationViewItem>();
                if (item && !m_onHome && m_subpage &&
                    unbox_value_or<int32_t>(item.Tag(), -100) == static_cast<int32_t>(m_page))
                    GoUp();
            });

        // Unsaved work in the layout designer: ask before the window (and the designer) closes.
        ui.window.AppWindow().Closing(
            [this](auto&&, Microsoft::UI::Windowing::AppWindowClosingEventArgs const& args)
            {
                if (!m_ui || m_ui->closing || !m_ui->designer ||
                    !winrt::get_self<winrt::AltTabPlus_UI::implementation::DesignerView>(m_ui->designer)->Modified())
                    return;
                args.Cancel(true);
                AskToSaveDesigner();
            });

        // "Saved, Undo" goes away by itself, but not while it's being used.
        ui.toastTimer = ui.window.DispatcherQueue().CreateTimer();
        ui.toastTimer.Interval(std::chrono::seconds(6));
        ui.toastTimer.IsRepeating(false);
        ui.toastTimer.Tick(
            [this](auto&&, auto&&)
            {
                if (m_ui)
                    HideSaved();
            });
        shell.SavedToast().PointerEntered([this](auto&&, auto&&) { m_ui->toastTimer.Stop(); });
        shell.SavedToast().PointerExited([this](auto&&, auto&&) { m_ui->toastTimer.Start(); });
        shell.UndoButton().GotFocus([this](auto&&, auto&&) { m_ui->toastTimer.Stop(); });
        shell.UndoButton().LostFocus([this](auto&&, auto&&) { m_ui->toastTimer.Start(); });
        shell.UndoButton().Click([this](auto&&, auto&&) { UndoLast(); });
        shell.UndoAccelerator().Invoked(
            [this](auto&&, Microsoft::UI::Xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args)
            {
                // The layout designer has its own undo.
                if (!DesignerShown() && m_editor->CanUndo())
                {
                    UndoLast();
                    args.Handled(true);
                }
            });
        shell.RevertLink().Click(
            [this](auto&&, auto&&)
            {
                m_editor->RevertToSaved();
                RedrawPage();
                ShowSaved();
            });

        // The first page is filled before the window is laid out, so name the header when it loads too.
        shell.MoreOptions().Loaded(
            [this](auto&&, auto&&)
            {
                auto& s = m_ui->shell;
                NameExpanderHeader(s->MoreOptions(), Tr("settings.moreOptions", L"More options"),
                                   std::wstring(s->MoreOptionsSummary().Text()));
            });
        shell.ResetPageLink().Click(
            [this](auto&&, auto&&)
            {
                if (m_onHome || m_page >= m_pages.size())
                    return;
                m_editor->ResetPage(ShownPage());
                RedrawPage();
                ShowSaved();
            });

        m_onHome = true; // a new window opens on Home, like Windows Settings
        RebuildPages();
        if (!m_editor->LoadIssues().empty())
        {
            ui.error.Title(Tr("settings3.settingsJsonHasProblemsThe",
                              L"The settings file has problems; the defaults are used for those settings"));
            ui.error.Message(ToUtf16(m_editor->LoadIssues().front().message));
            ui.error.IsOpen(true);
        }
    }

    void SettingsWindow::RebuildPages()
    {
        if (!m_ui)
            return;
        auto& ui                  = *m_ui;
        const std::string current = m_page < m_pages.size() ? m_pages[m_page].title : std::string();
        const std::string currentSubpage =
            m_page < m_pages.size() && m_subpage && *m_subpage < m_pages[m_page].subpages.size()
                ? m_pages[m_page].subpages[*m_subpage].title
                : std::string();
        m_pages    = Settings::BuildPages(m_registry);
        m_building = true;
        ui.nav.MenuItems().Clear();
        const auto add = [&](const std::wstring& title, wchar_t glyph, int32_t tag)
        {
            NavigationViewItem item;
            item.Content(box_value(hstring(title)));
            // The menu's own text colour, light or dark, like every other icon.
            FontIcon icon;
            icon.Glyph(hstring(std::wstring(1, glyph)));
            item.Icon(icon);
            item.Tag(box_value(tag));
            ui.nav.MenuItems().Append(item);
        };
        add(Tr("settings.home", L"Home"), L'\uE80F', kHomeTag);
        std::size_t select = 0;
        for (std::size_t i = 0; i < m_pages.size(); ++i)
        {
            add(PageTitleOf(m_pages[i]), GlyphOf(m_pages[i].title), static_cast<int32_t>(i));
            if (m_pages[i].title == current)
                select = i;
        }
        m_building = false;
        if (m_onHome)
            ShowHome();
        else
            ShowPage(select, SubpageOf(select, currentSubpage));
    }

    std::optional<std::size_t> SettingsWindow::SubpageOf(std::size_t page, std::string_view title) const
    {
        const auto& subpages = m_pages[page].subpages;
        const auto found = std::find_if(subpages.begin(), subpages.end(),
                                        [&](const Settings::SettingsPage& subpage) { return subpage.title == title; });
        if (title.empty() || found == subpages.end())
            return std::nullopt;
        return static_cast<std::size_t>(found - subpages.begin());
    }

    const Settings::SettingsPage& SettingsWindow::ShownPage() const
    {
        const auto& page = m_pages[m_page];
        return m_subpage && *m_subpage < page.subpages.size() ? page.subpages[*m_subpage] : page;
    }

    bool SettingsWindow::OnSubpage(std::string_view title) const
    {
        return !m_onHome && m_page < m_pages.size() && m_subpage && ShownPage().title == title;
    }

    bool SettingsWindow::DesignerShown() const
    {
        return m_ui && m_ui->shell->DesignerHost().Child();
    }

    void SettingsWindow::SetTitle(std::vector<std::wstring> crumbs)
    {
        auto items = single_threaded_observable_vector<Windows::Foundation::IInspectable>();
        for (auto& crumb : crumbs)
            items.Append(box_value(hstring(crumb)));
        m_ui->title.ItemsSource(items);
        const bool back = !m_onHome && m_subpage.has_value();
        m_ui->shell->AppTitleBar().IsBackButtonVisible(back);
        m_ui->shell->AppTitleBar().IsBackButtonEnabled(back);
    }

    bool SettingsWindow::GoUp()
    {
        if (!m_ui || m_onHome || !m_subpage)
            return false;
        ShowPage(m_page);
        return true;
    }

    void SettingsWindow::ShowPage(std::size_t index, std::optional<std::size_t> subpage)
    {
        if (!m_ui || index >= m_pages.size())
            return;
        auto& ui        = *m_ui;
        const auto& top = m_pages[index];
        if (subpage && *subpage >= top.subpages.size())
            subpage.reset();
        m_page    = index;
        m_subpage = subpage;
        m_onHome  = false;
        SelectNavItem(static_cast<int32_t>(index));
        const auto& page = ShownPage();
        if (subpage)
            SetTitle({PageTitleOf(top), SubpageTitle(top, page)});
        else
            SetTitle({PageTitleOf(top)});
        m_building = true;
        // "Reset this page" only where the page has settings of its own.
        ClearPage(!page.settings.empty() || !page.advanced.empty());
        ui.scroller.ChangeView(nullptr, 0.0, nullptr, true); // a new page starts at the top

        const auto list = single_threaded_observable_vector<Windows::Foundation::IInspectable>();
        if (subpage)
            FillSubpage(page, list);
        else
            FillPage(page, list);
        ShowCards(list);
        FillMoreOptions(page);
        m_building = false;
        Refresh();
        AnimatePageIn(static_cast<int32_t>(index) + (subpage ? 1000 * (static_cast<int32_t>(*subpage) + 1) : 0));
    }

    // What fits a window at once; the rest follows while the page slides in.
    void SettingsWindow::ShowCards(const SettingList& list)
    {
        std::vector<Windows::Foundation::IInspectable> items(list.Size(), nullptr);
        list.GetMany(0, items);
        m_ui->list = GradualList::Show(m_ui->shell->SettingsList(), std::move(items), kFirstCards);
    }

    // A page's settings under their headings, with the parts the window builds itself where they
    // belong among them.
    void SettingsWindow::FillPage(const Settings::SettingsPage& page, const SettingList& list)
    {
        if (page.title == "Appearance")
            AppendLookPreview(list);
        std::string lastSection;
        for (const auto* definition : page.settings)
        {
            if (!definition->section.empty() && definition->section != lastSection)
            {
                lastSection = definition->section;
                if (lastSection == "Window positions")
                    AppendProfiles(list);
                AppendHeading(list, Tr("section." + lastSection, ToUtf16(lastSection)));
                if (lastSection == "Keyboard")
                    AppendShortcuts(list, L"main");
                if (lastSection == "Startup and permissions")
                    AppendStartupCards(list);
            }
            AppendSetting(page, *definition, list);
            AppendSubpageCards(list, definition->key);
        }
        if (page.title == "Apps & games")
        {
            AppendHeading(list, Tr("section.appRules", L"Rules for apps"));
            winrt::AltTabPlus_UI::RulesPage rules;
            winrt::get_self<winrt::AltTabPlus_UI::implementation::RulesPage>(rules)->Attach(*this);
            AppendPart(list, {}, rules);
        }
        if (page.title == "System")
        {
            AppendHeading(list, Tr("section.backup", L"Backup and restore"));
            AppendBackup(list, L"backup");
            AppendHeading(list, Tr("section.more", L"Help and more"));
        }
        AppendSubpageCards(list, {});
        if (page.title == "System")
            AppendAbout(list);
    }

    void SettingsWindow::FillSubpage(const Settings::SettingsPage& page, const SettingList& list)
    {
        using namespace winrt::AltTabPlus_UI;
        auto& ui = *m_ui;
        for (const auto* definition : page.settings)
            AppendSetting(page, *definition, list);
        if (page.title == kAllShortcuts)
        {
            AppendShortcuts(list, L"all");
        }
        else if (page.title == kAdvanced)
        {
            AppendFileCards(list);
        }
        else if (page.title == kCustomise)
        {
            FillCustomise(list);
        }
        else if (page.title == kDiagnostics)
        {
            if (!ui.diagnosticsPage)
            {
                ui.diagnosticsPage = DiagnosticsPage();
                winrt::get_self<implementation::DiagnosticsPage>(ui.diagnosticsPage)->Attach(*this, m_appDiagnostics);
            }
            else
            {
                winrt::get_self<implementation::DiagnosticsPage>(ui.diagnosticsPage)->Refresh();
            }
            ui.rows.Children().Append(ui.diagnosticsPage);
        }
        else if (page.title == kMoreLooks)
        {
            AppendBackup(list, L"share");
            // Reads the gallery again each time it's shown (it's the only place that goes online,
            // so showing it is the user asking to).
            if (!ui.galleryPage)
            {
                ui.galleryPage = GalleryPage();
                winrt::get_self<implementation::GalleryPage>(ui.galleryPage)->Attach(*this);
            }
            ui.rows.Children().Append(StyledText(Tr("settings.gallery", L"Gallery"), L"SettingsSectionHeaderStyle"));
            ui.rows.Children().Append(ui.galleryPage);
            winrt::get_self<implementation::GalleryPage>(ui.galleryPage)->LoadAsync();
        }
    }

    // The advanced settings, and what goes with them, under More options at the end of the page.
    void SettingsWindow::FillMoreOptions(const Settings::SettingsPage& page)
    {
        auto& shell            = *m_ui->shell;
        const std::size_t from = m_ui->cards.size();
        const auto list        = single_threaded_observable_vector<Windows::Foundation::IInspectable>();
        for (const auto* definition : page.advanced)
            AppendSetting(page, *definition, list);
        if (page.title == "Search & tabs")
            AppendMemoryCards(list);
        std::wstring names;
        for (std::size_t i = from; i < m_ui->cards.size(); ++i)
        {
            m_ui->cards[i].advanced = true;
            if (!m_ui->cards[i].owner && names.size() < 80)
                names += (names.empty() ? L"" : L", ") + std::wstring(m_ui->cards[i].item->Header());
        }
        shell.AdvancedList().ItemsSource(list);
        if (list.Size() == 0)
            return;
        shell.MoreOptionsSummary().Text(names);
        shell.MoreOptions().IsExpanded(false);
        shell.MoreOptions().Visibility(Visibility::Visible);
        NameExpanderHeader(shell.MoreOptions(), Tr("settings.moreOptions", L"More options"), names);
    }

    // ---- What goes on a page ----------------------------------------------------------------

    void SettingsWindow::AppendCard(const SettingList& list, const ItemPtr& item)
    {
        list.Append(item.as<winrt::AltTabPlus_UI::SettingItem>());
        m_ui->cards.push_back({item, nullptr});
    }

    void SettingsWindow::AppendInside(const ItemPtr& owner, const ItemPtr& item)
    {
        owner->AddChild(*item);
        m_ui->cards.push_back({item, owner});
    }

    void SettingsWindow::AppendHeading(const SettingList& list, const std::wstring& text)
    {
        Item::Options options;
        options.kind   = L"section";
        options.first  = list.Size() == 0; // the page's title already leaves room above it
        options.header = text;
        list.Append(winrt::make_self<Item>(std::move(options)).as<winrt::AltTabPlus_UI::SettingItem>());
    }

    // The list's items that are elements are shown as they are, among the cards.
    void SettingsWindow::AppendPart(const SettingList& list, std::string key, const FrameworkElement& element,
                                    std::function<void()> refresh)
    {
        list.Append(element);
        m_ui->parts.push_back({std::move(key), element, std::move(refresh)});
    }

    void SettingsWindow::AppendSetting(const Settings::SettingsPage& page,
                                       const Settings::SettingDefinition& definition, const SettingList& list)
    {
        using namespace winrt::AltTabPlus_UI;
        using Settings::SettingControl;
        // Which profile is in use is no question until there is one.
        if (definition.key == "profiles.active" && LoadProfilesFile(m_registry).profiles.empty())
            return;
        switch (definition.control)
        {
        case SettingControl::Look: AppendLook(list, definition.key, 2); return;
        case SettingControl::Apps:
        {
            AppListEditor apps;
            auto* self = winrt::get_self<implementation::AppListEditor>(apps);
            self->Attach(*this, definition.key);
            AppendPart(list, definition.key, apps, [self] { self->Refresh(); });
            return;
        }
        case SettingControl::Positions:
        {
            PositionsPage positions;
            auto* self = winrt::get_self<implementation::PositionsPage>(positions);
            self->Attach(*this);
            AppendPart(list, definition.key, positions, [self] { self->Refresh(); });
            return;
        }
        case SettingControl::Fullscreen:
            // One card for its two settings, at the first.
            if (std::none_of(m_ui->cards.begin(), m_ui->cards.end(),
                             [&](const Ui::Card& card) { return card.item->IsFor(definition.key); }))
                AppendCard(list, MakeFullscreenItem());
            return;
        default: break;
        }
        if (!definition.group.empty())
        {
            // One card for the group, at its first setting.
            if (const auto first = std::find_if(page.settings.begin(), page.settings.end(),
                                                [&](const auto* other) { return other->group == definition.group; });
                first != page.settings.end() && *first == &definition)
                AppendGroup(list, definition.group);
            return;
        }
        const auto item = MakeItem(definition);
        AppendCard(list, item);
        // Its sub-settings go inside its card, which opens like a drop-down.
        for (const auto* child : page.ChildrenOf(definition.key))
            AppendInside(item, MakeItem(*child));
        if (definition.key == "general.checkForUpdates" && m_checkForUpdates)
            AppendInside(item, MakeCheckNowItem());
    }

    // A card of tick boxes.
    void SettingsWindow::AppendGroup(const SettingList& list, const std::string& name)
    {
        Item::Options options;
        options.kind   = L"group";
        options.header = Tr("group." + name, ToUtf16(name));
        if (const auto* group = m_registry.FindGroup(name))
        {
            options.glyph       = IconOf(group->icon);
            options.description = Tr("group." + name + ".description", ToUtf16(group->description));
        }
        std::vector<const Settings::SettingDefinition*> settings;
        for (const auto& definition : m_registry.All())
        {
            if (definition.group == name)
            {
                settings.push_back(&definition);
                options.keys.push_back(definition.key);
            }
        }
        options.reset   = [this, keys = options.keys](const std::string&) { ResetSettings(keys); };
        const auto card = winrt::make_self<Item>(std::move(options));
        AppendCard(list, card);
        for (const auto* definition : settings)
            AppendInside(card, MakeItem(*definition));
    }

    // Full-screen games: one choice, two settings.
    ItemPtr SettingsWindow::MakeFullscreenItem()
    {
        using Settings::FullscreenChoice;
        static constexpr std::pair<const char*, FullscreenChoice> kChoices[] = {
            {"windows", FullscreenChoice::Windows},
            {"last", FullscreenChoice::LastWindow},
            {"switcher", FullscreenChoice::Switcher}};
        Item::Options options;
        options.kind        = L"choice";
        options.glyph       = IconOf("Game");
        options.header      = Tr("games.fullScreen", L"When a game is full screen");
        options.description = Tr("games.fullScreenDetail", L"What Alt+Tab does then");
        options.values      = {"windows", "last", "switcher"};
        options.labels      = {Tr("games.windows", L"Let Windows handle Alt+Tab"),
                               Tr("games.lastWindow", L"Go straight to the last window"),
                               Tr("games.switcher", L"Show the switcher")};
        options.keys        = {"input.passThroughFullscreen", "switcher.gameMode"};
        options.read        = [this]
        {
            const auto now = Settings::FullscreenChoiceOf(m_editor->Values());
            for (const auto& [name, choice] : kChoices)
            {
                if (choice == now)
                    return Settings::Json(name);
            }
            return Settings::Json("windows");
        };
        options.changed = [this](const std::string&, Settings::Json value)
        {
            for (const auto& [name, choice] : kChoices)
            {
                if (value == Settings::Json(name))
                    Changed(Settings::FullscreenSettings(choice));
            }
        };
        options.reset = [this, keys = options.keys](const std::string&) { ResetSettings(keys); };
        auto item     = winrt::make_self<Item>(std::move(options));
        item->Load(item->Reader()());
        return item;
    }

    ItemPtr SettingsWindow::MakeAction(const std::wstring& glyph, const std::wstring& header,
                                       const std::wstring& description, const std::wstring& button,
                                       std::function<void()> action, bool inside)
    {
        Item::Options options;
        options.kind        = L"action";
        options.local       = true;
        options.child       = inside;
        options.glyph       = glyph;
        options.header      = header;
        options.description = description;
        options.button      = button;
        options.open        = std::move(action);
        return winrt::make_self<Item>(std::move(options));
    }

    ItemPtr SettingsWindow::MakeCheckNowItem()
    {
        // The answer comes back on this thread, maybe after the page (or the window) has gone.
        const auto card = std::make_shared<winrt::weak_ref<Item>>();
        const auto item = MakeAction(
            {}, Tr("updates.now", L"Check now"), Tr("updates.nowDetail", L"Look for a new version"),
            Tr("updates.check", L"Check"),
            [this, card]
            {
                if (const auto self = card->get())
                {
                    self->SetCanPress(false);
                    self->SetDescription(Tr("about.checking", L"Checking…"));
                }
                m_checkForUpdates(
                    [card](std::wstring answer)
                    {
                        if (const auto self = card->get())
                        {
                            self->SetDescription(std::move(answer));
                            self->SetCanPress(true);
                        }
                    });
            },
            true);
        *card = item->get_weak();
        return item;
    }

    // What search has learned and the windows you closed: each can be forgotten, once a visit.
    void SettingsWindow::AppendMemoryCards(const SettingList& list)
    {
        const auto add = [&](const char* icon, const std::wstring& header, const std::wstring& description,
                             const std::wstring& button, bool (Engine::EngineCore::*clear)())
        {
            const auto card = std::make_shared<winrt::weak_ref<Item>>();
            const auto item = MakeAction(
                IconOf(icon), header, description, button,
                [this, card, clear]
                {
                    if (!m_engine || !(m_engine->*clear)())
                    {
                        Notify(false, Tr("settings.notCleared", L"That couldn't be cleared"),
                               Tr("settings.notClearedDetail", L"The switcher isn't running, or its file is in use."));
                        return;
                    }
                    if (const auto self = card->get())
                        self->SetCanPress(false);
                });
            *card = item->get_weak();
            AppendCard(list, item);
        };
        add("History", Tr("settings.learnedSearches", L"What search has learned"),
            Tr("settings.learnedSearchesHelp", L"Which window you picked for what you typed"),
            Tr("settings.forget", L"Forget"), &Engine::EngineCore::ClearSearchMemory);
        add("Recent", Tr("settings.closedWindows", L"Recently closed windows"),
            Tr("settings.closedWindowsHelp", L"The titles of the last 30 windows you closed"),
            Tr("settings.clear", L"Clear"), &Engine::EngineCore::ClearHistory);
    }

    // The theme or layout tiles.
    void SettingsWindow::AppendLook(const SettingList& list, const std::string& key, int rows)
    {
        winrt::AltTabPlus_UI::LookPicker picker;
        auto* self = winrt::get_self<winrt::AltTabPlus_UI::implementation::LookPicker>(picker);
        self->Attach(*this,
                     key == "appearance.theme" ? Customization::CatalogKind::Theme : Customization::CatalogKind::Layout,
                     rows);
        AppendPart(list, key, picker, [self] { self->Refresh(); });
    }

    // The switcher as it looks now, at the top of Appearance.
    void SettingsWindow::AppendLookPreview(const SettingList& list)
    {
        Border frame;
        frame.Style(AppStyle(L"SettingsPreviewStyle"));
        const auto shown = std::make_shared<Settings::Json>();
        AppendPart(list, {}, frame,
                   [this, frame, shown]
                   {
                       const auto& values = m_editor->Values();
                       Settings::Json now = Settings::Json::array();
                       for (const char* key : {"appearance.theme", "appearance.layout", "appearance.colorMode",
                                               "appearance.textScale", "appearance.previewScale"})
                           now.push_back(values.Get(key));
                       if (now == *shown)
                           return;
                       *shown       = now;
                       auto preview = LookPreview({now[0], now[1], now[2], now[3], now[4]}, 560);
                       preview.HorizontalAlignment(HorizontalAlignment::Center);
                       frame.Child(preview);
                   });
    }

    void SettingsWindow::AppendShortcuts(const SettingList& list, std::wstring_view part)
    {
        winrt::AltTabPlus_UI::ShortcutsPage shortcuts;
        auto* self = winrt::get_self<winrt::AltTabPlus_UI::implementation::ShortcutsPage>(shortcuts);
        self->Attach(*this);
        self->ShowOnly(part);
        AppendPart(list, {}, shortcuts,
                   [this, self, keymap = m_editor->Values().GetString("input.keymap")]() mutable
                   {
                       // Another set of shortcuts was chosen.
                       if (const auto now = m_editor->Values().GetString("input.keymap"); now != keymap)
                       {
                           keymap = now;
                           self->Refresh();
                       }
                   });
    }

    void SettingsWindow::AppendProfiles(const SettingList& list)
    {
        winrt::AltTabPlus_UI::ProfilesPage profiles;
        winrt::get_self<winrt::AltTabPlus_UI::implementation::ProfilesPage>(profiles)->Attach(*this);
        AppendPart(list, {}, profiles);
        AppendHeading(list, Tr("section.workspaces", L"Workspaces"));
        AppendShortcuts(list, L"workspaces");
    }

    void SettingsWindow::AppendBackup(const SettingList& list, std::wstring_view part)
    {
        winrt::AltTabPlus_UI::BackupPage backup;
        auto* self = winrt::get_self<winrt::AltTabPlus_UI::implementation::BackupPage>(backup);
        self->Attach(*this);
        self->ShowOnly(part);
        AppendPart(list, {}, backup);
    }

    // About, folded away at the end of System.
    void SettingsWindow::AppendAbout(const SettingList& list)
    {
        Item::Options options;
        options.kind   = L"group";
        options.local  = true;
        options.glyph  = IconOf("Info");
        options.header = Tr("settings.aboutApp", L"About AltTab+");
        options.description =
            Format(Tr("settings.home.version", L"Version {0}"), {ToUtf16(Common::kVersion)}) + L" · " + KindSentence();
        const auto about = winrt::make_self<Item>(std::move(options));
        AppendCard(list, about);
        const std::wstring open = Tr("about.open", L"Open");
        const auto link         = [&](const std::wstring& header, const std::wstring& description, std::wstring address)
        {
            AppendInside(about, MakeAction(
                                    {}, header, description, open,
                                    [address = std::move(address)] { Common::OpenAsUser(address); }, true));
        };
        link(Tr("about.releases", L"Release notes"), Tr("about.releasesDetail", L"What changed in each version"),
             L"https://github.com/Reuben-Miller-03/AltTabPlus/releases");
        link(Tr("about.problems", L"Problems and ideas"),
             Tr("about.problemsDetail", L"Report a problem or ask for a feature on GitHub"),
             L"https://github.com/Reuben-Miller-03/AltTabPlus/issues");
        link(Tr("about.privacyTitle", L"Privacy"),
             Tr("about.privacy", L"No accounts and no usage data. It goes online only for updates and the gallery."),
             L"https://github.com/Reuben-Miller-03/AltTabPlus/blob/master/website/docs/help/privacy.mdx");
        const auto notices = Engine::CurrentExecutable().parent_path() / L"THIRD-PARTY-NOTICES.txt";
        std::error_code error;
        if (std::filesystem::exists(notices, error))
            link(Tr("about.notices", L"Third-party notices"),
                 Tr("about.noticesDetail", L"The open-source software AltTab+ is built with"), notices.wstring());
    }

    // ---- Customise this look -------------------------------------------------------------------

    // One page for everything about a look: its colours (the theme), its layout, and the card.
    // The choice between them and the preview stay put while the settings scroll.
    void SettingsWindow::FillCustomise(const SettingList& list)
    {
        auto& ui = *m_ui;
        SelectorBar tabs;
        Automation::AutomationProperties::SetName(tabs, Tr("customise.what", L"What to customise"));
        for (const auto& name :
             {Tr("customise.colours", L"Colours"), Tr("customise.layout", L"Layout"), Tr("customise.card", L"Card")})
        {
            SelectorBarItem tab;
            tab.Text(name);
            tabs.Items().Append(tab);
        }
        tabs.SelectedItem(tabs.Items().GetAt(static_cast<uint32_t>(m_customiseTab)));
        tabs.SelectionChanged(
            [this](SelectorBar const& bar, auto&&)
            {
                uint32_t index = 0;
                if (!bar.SelectedItem() || !bar.Items().IndexOf(bar.SelectedItem(), index) ||
                    static_cast<int>(index) == m_customiseTab)
                    return;
                m_customiseTab = static_cast<int>(index);
                // After the click: showing the page replaces the bar that was clicked.
                m_ui->window.DispatcherQueue().TryEnqueue(
                    [this]
                    {
                        if (m_ui && OnSubpage(kCustomise))
                            ShowPage(m_page, m_subpage);
                    });
            });
        StackPanel pinned;
        pinned.Spacing(8);
        pinned.Children().Append(tabs);
        ui.shell->PinnedHost().Child(pinned);
        if (m_customiseTab == kCardTab)
        {
            ShowDesigner();
            return;
        }
        Border frame;
        frame.Style(AppStyle(L"SettingsPreviewStyle"));
        frame.Padding({16, 12, 16, 12});
        pinned.Children().Append(frame);
        winrt::AltTabPlus_UI::DocumentEditorPage editor;
        winrt::get_self<winrt::AltTabPlus_UI::implementation::DocumentEditorPage>(editor)->Attach(
            *this, m_customiseTab == 0 ? Customization::CatalogKind::Theme : Customization::CatalogKind::Layout,
            [frame](FrameworkElement preview)
            {
                preview.HorizontalAlignment(HorizontalAlignment::Center);
                frame.Child(preview);
            });
        AppendPart(list, {}, editor);
    }

    // ---- Home ----------------------------------------------------------------------------------

    // Home: the app and whether it's on, anything that needs attention, the settings most people
    // come for, and one thing they may not know about.
    void SettingsWindow::ShowHome()
    {
        if (!m_ui)
            return;
        m_onHome = true;
        SelectNavItem(kHomeTag);
        SetTitle({Tr("settings.home", L"Home")});
        m_building = true;
        ClearPage(false);
        m_ui->scroller.ChangeView(nullptr, 0.0, nullptr, true);

        const auto list = single_threaded_observable_vector<Windows::Foundation::IInspectable>();
        winrt::AltTabPlus_UI::HomeHeader header;
        winrt::get_self<winrt::AltTabPlus_UI::implementation::HomeHeader>(header)->Attach(*this);
        AppendPart(list, {}, header);
        AppendAttention(list);

        AppendHeading(list, Tr("home.common", L"Common settings"));
        AppendShortcuts(list, L"main");
        const Settings::SettingsPage none;
        if (const auto* sort = m_registry.Find("switcher.sort"))
            AppendSetting(none, *sort, list);
        AppendHeading(list, Tr("section.Theme", L"Theme"));
        AppendLook(list, "appearance.theme", 1);
        AppendHeading(list, Tr("section.Layout", L"Layout"));
        AppendLook(list, "appearance.layout", 1);

        // The first of these that's off.
        for (const char* key : {"appearance.peek", "switcher.predict", "switcher.oneEntryPerApp", "history.inSwitcher",
                                "input.winTab", "mouse.hoverSelect"})
        {
            const auto* definition = m_registry.Find(key);
            if (!definition || m_editor->Values().GetBool(key))
                continue;
            AppendHeading(list, Tr("home.tryNew", L"Try something new"));
            AppendSetting(none, *definition, list);
            break;
        }
        ShowCards(list);
        m_building = false;
        Refresh();
        AnimatePageIn(kHomeTag);
    }

    // Only what's wrong, each with the button that puts it right.
    void SettingsWindow::AppendAttention(const SettingList& list)
    {
        const std::wstring warning = L"\uE7BA";
        std::vector<ItemPtr> cards;
        // After the click: Home is drawn again without the card that was clicked.
        const auto then = [this](std::function<void()> action) -> std::function<void()>
        {
            return [this, action = std::move(action)]
            {
                action();
                m_ui->window.DispatcherQueue().TryEnqueue(
                    [this]
                    {
                        if (m_ui && m_onHome)
                            ShowHome();
                    });
            };
        };
        if (m_engine)
        {
            const auto state = m_engine->DiagnosticsJson();
            const auto input = state.value("input", Settings::Json::object());
            if (input.value("paused", false))
                cards.push_back(MakeAction(warning, Tr("home.isPaused", L"AltTab+ is paused"),
                                           Tr("home.isPausedDetail", L"Alt+Tab opens Windows' own switcher"),
                                           Tr("home.resume", L"Resume"), then([this] { m_engine->Resume(); })));
            else if (!input.value("hookInstalled", true))
                cards.push_back(MakeAction(warning, Tr("home.noKeys", L"AltTab+ can't see the keyboard"),
                                           Tr("home.noKeysDetail", L"Alt+Tab opens Windows' own switcher until it can"),
                                           Tr("home.diagnose", L"Open Diagnostics"),
                                           [this] { ShowPageSoon("System", kDiagnostics); }));
            const auto problems =
                state.value("keymap", Settings::Json::object()).value("problems", Settings::Json::array());
            if (!problems.empty())
                cards.push_back(MakeAction(warning, Tr("home.clash", L"A shortcut can't be used"),
                                           problems.front().is_string() ? ToUtf16(problems.front().get<std::string>())
                                                                        : std::wstring(),
                                           Tr("home.showShortcuts", L"Show shortcuts"),
                                           [this] { ShowPageSoon("Keyboard & mouse", kAllShortcuts); }));
        }
        if (!Engine::StartsWithWindows())
            cards.push_back(MakeAction(warning, Tr("home.noStartup", L"AltTab+ doesn't start with Windows"),
                                       Tr("home.noStartupDetail", L"After you next sign in, Alt+Tab is Windows' own"),
                                       Tr("home.turnOn", L"Turn on"),
                                       then([] { Engine::SetStartsWithWindows(true); })));
        // Someone who turned the reminder off (System) knows.
        if (Common::CurrentRights() == Common::Rights::CanElevate && m_restartElevated &&
            m_editor->Values().GetBool("general.adminNotice"))
            cards.push_back(MakeAction(warning, Tr("home.noAdmin", L"Alt+Tab stops working over some windows"),
                                       Tr("home.noAdminDetail", L"Those of programs running as administrator"),
                                       Tr("settings.admin.restart", L"Restart as administrator"), m_restartElevated));
        if (cards.empty())
            return;
        AppendHeading(list, Tr("home.attention", L"Needs attention"));
        for (const auto& card : cards)
            AppendCard(list, card);
    }

    // After the click that asked for it: showing the page replaces what was clicked.
    void SettingsWindow::ShowPageSoon(std::string_view page, std::string_view subpage)
    {
        m_ui->window.DispatcherQueue().TryEnqueue(
            [this, page = std::string(page), subpage = std::string(subpage)]
            {
                for (std::size_t i = 0; m_ui && i < m_pages.size(); ++i)
                {
                    if (m_pages[i].title == page)
                    {
                        ShowPage(i, SubpageOf(i, subpage));
                        return;
                    }
                }
            });
    }

    // The window's own title bar: Back, the menu button while the menu is folded, the app's icon and
    // name, and the search box, on the same Mica as the page.
    void SettingsWindow::BuildTitleBar()
    {
        auto& ui = *m_ui;
        auto bar = ui.shell->AppTitleBar();
        ui.window.ExtendsContentIntoTitleBar(true);
        ui.window.SetTitleBar(bar);
        const auto system = ui.window.AppWindow().TitleBar();
        system.PreferredHeightOption(Microsoft::UI::Windowing::TitleBarHeightOption::Tall);
        system.PreferredTheme(Microsoft::UI::Windowing::TitleBarTheme::UseDefaultAppMode);
        Media::Imaging::BitmapImage logo;
        logo.UriSource(
            Windows::Foundation::Uri((Engine::CurrentExecutable().parent_path() / L"Assets" / L"Logo.png").wstring()));
        ImageIconSource icon;
        icon.ImageSource(logo);
        bar.BackRequested([this](auto&&, auto&&) { GoUp(); });
        bar.PaneToggleRequested([this](auto&&, auto&&) { m_ui->nav.IsPaneOpen(!m_ui->nav.IsPaneOpen()); });
        const auto showToggle = [bar, icon](NavigationView const& nav)
        {
            const auto mode = nav.DisplayMode();
            bar.IsPaneToggleButtonVisible(mode != NavigationViewDisplayMode::Expanded);
            // A narrow window's title bar has room for the search box or the icon, not both.
            bar.IconSource(mode == NavigationViewDisplayMode::Minimal ? nullptr : icon);
        };
        ui.nav.DisplayModeChanged([showToggle](NavigationView const& nav, auto&&) { showToggle(nav); });
        ui.nav.Loaded([showToggle](auto&& nav, auto&&) { showToggle(nav.template as<NavigationView>()); });
    }

    void SettingsWindow::ShowSaved()
    {
        if (!m_ui || !m_editor->CanUndo())
            return;
        auto toast = m_ui->shell->SavedToast();
        toast.Visibility(Visibility::Visible);
        m_ui->toastTimer.Stop();
        m_ui->toastTimer.Start();
        if (const auto peer = Automation::Peers::FrameworkElementAutomationPeer::FromElement(m_ui->shell->UndoButton()))
            peer.RaiseNotificationEvent(Automation::Peers::AutomationNotificationKind::ActionCompleted,
                                        Automation::Peers::AutomationNotificationProcessing::MostRecent,
                                        Tr("settings.saved", L"Saved"), L"settingSaved");
    }

    void SettingsWindow::HideSaved()
    {
        m_ui->toastTimer.Stop();
        m_ui->shell->SavedToast().Visibility(Visibility::Collapsed);
    }

    // Takes back the last change; the message stays while there's more to undo.
    void SettingsWindow::UndoLast()
    {
        m_editor->Undo();
        RedrawPage();
        if (m_editor->CanUndo())
            ShowSaved();
        else
            HideSaved();
    }

    // Start with Windows and administrator rights: cards like the others, kept by Windows rather
    // than settings.json.
    void SettingsWindow::AppendStartupCards(const SettingList& list)
    {
        const auto add = [&](Item::Options options)
        {
            options.local = true;
            auto item     = winrt::make_self<Item>(std::move(options));
            AppendCard(list, item);
            return item;
        };
        Item::Options start;
        start.kind        = L"toggle";
        start.glyph       = std::wstring(1, Settings::SettingIconGlyph("Power"));
        start.header      = Tr("settings.startWithWindows", L"Start with Windows");
        start.description = Tr("settings.runAlttabplusWhenYouSign", L"Run AltTab+ when you sign in");
        start.changed     = [](const std::string&, Settings::Json on)
        {
            if (!Engine::SetStartsWithWindows(on.get<bool>()))
                ATP_LOG_WARN("Couldn't change Start with Windows");
        };
        add(std::move(start))->Load(Engine::StartsWithWindows());

        // Only while running without administrator rights the user has.
        if (Common::CurrentRights() != Common::Rights::CanElevate)
            return;
        AppendCard(list, MakeAction(IconOf("Admin"), Tr("settings.admin.header", L"Administrator rights"),
                                    Tr("settings.admin.description",
                                       L"Without them, Alt+Tab stops working over programs that have them"),
                                    Tr("settings.admin.restart", L"Restart as administrator"),
                                    [this]
                                    {
                                        if (m_restartElevated)
                                            m_restartElevated();
                                    }));
    }

    // The settings as files, for people who'd rather edit them.
    void SettingsWindow::AppendFileCards(const SettingList& list)
    {
        const auto add =
            [&](const char* icon, std::wstring header, std::wstring description, std::function<void()> open)
        {
            Item::Options options;
            options.kind        = L"page";
            options.trailing    = L"\uE8A7"; // opens outside this window
            options.glyph       = std::wstring(1, Settings::SettingIconGlyph(icon));
            options.header      = std::move(header);
            options.description = std::move(description);
            options.open        = std::move(open);
            AppendCard(list, winrt::make_self<Item>(std::move(options)));
        };
        add("Edit", Tr("settings.editAsJson", L"Edit as JSON"),
            Tr("settings.editAsJsonDetail", L"Open the settings file in your editor"), [this] { EditAsJson(); });
        add("Folder", Tr("settings.openSettingsFolder", L"Open settings folder"),
            Tr("settings.openSettingsFolderDetail", L"Themes, layouts, rules and logs are kept here"),
            []
            {
                const auto path = Engine::AppDataFolder();
                std::error_code error;
                std::filesystem::create_directories(path, error);
                Common::OpenAsUser(path);
            });
    }

    // The cards of the shown page's sub-pages that come after the setting `after` ("" = the
    // page's end), like Windows Settings' navigation cards.
    void SettingsWindow::AppendSubpageCards(const SettingList& list, std::string_view after)
    {
        const auto& page = m_pages[m_page];
        for (const auto& inside : page.subpages)
        {
            if (inside.after != after)
                continue;
            Item::Options options;
            options.kind        = L"page";
            options.header      = SubpageTitle(page, inside);
            options.description = SubpageDetail(page, inside);
            options.glyph       = IconOf(inside.icon);
            options.open        = [this, title = page.title, subpage = inside.title] { ShowPageSoon(title, subpage); };
            AppendCard(list, winrt::make_self<Item>(std::move(options)));
        }
    }

    // Plays the page entrance (slide up and fade in) when a different page is shown; a page
    // drawn again (after Undo, a reset) stays still. Off when Windows' animation effects are off.
    void SettingsWindow::AnimatePageIn(int32_t tag)
    {
        if (!m_ui || m_ui->animatedPage == tag)
            return;
        m_ui->animatedPage = tag;
        if (!winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled())
            return;
        auto storyboard = m_ui->shell->Root()
                              .Resources()
                              .Lookup(box_value(L"PageEnterStoryboard"))
                              .as<Media::Animation::Storyboard>();
        storyboard.Stop();
        storyboard.Begin();
    }

    // Empties the page area. `settingsPage`: it has settings ("Reset this page").
    void SettingsWindow::ClearPage(bool settingsPage)
    {
        auto& ui    = *m_ui;
        auto& shell = *ui.shell;
        ui.rows.Children().Clear();
        ui.cards.clear();
        ui.parts.clear();
        ui.list.reset();
        shell.SettingsList().ItemsSource(nullptr);
        shell.AdvancedList().ItemsSource(nullptr);
        shell.MoreOptions().Visibility(Visibility::Collapsed);
        shell.RevertLink().Visibility(Visibility::Collapsed);
        shell.ResetPageLink().Visibility(settingsPage ? Visibility::Visible : Visibility::Collapsed);
        shell.PinnedHost().Child(nullptr);
        // The designer leaves the visual tree (so its shortcuts don't fire on other pages) but
        // stays alive with its work.
        if (DesignerShown())
            shell.PageColumn().MaxWidth(
                unbox_value<double>(Application::Current().Resources().Lookup(box_value(L"SettingsColumnMaxWidth"))));
        shell.DesignerHost().Child(nullptr);
        shell.DesignerHost().Visibility(Visibility::Collapsed);
        ui.scroller.Visibility(Visibility::Visible);
        if (ui.nav.PaneDisplayMode() != NavigationViewPaneDisplayMode::Auto)
            ui.nav.PaneDisplayMode(NavigationViewPaneDisplayMode::Auto);
    }

    // The view model behind one setting's card (SettingsShell.xaml picks the template by kind).
    ItemPtr SettingsWindow::MakeItem(const Settings::SettingDefinition& definition)
    {
        using Settings::SettingType;
        Item::Options options;
        options.key   = definition.key;
        options.child = !definition.parent.empty() || !definition.group.empty();
        if (const wchar_t glyph = Settings::SettingIconGlyph(definition.icon); glyph && !options.child)
            options.glyph = std::wstring(1, glyph);
        options.header = NameOf(definition);
        if (!definition.description.empty())
            options.description = Tr("setting." + definition.key + ".description", ToUtf16(definition.description));
        if (definition.requiresRestart)
            options.note = Tr("settings.takesEffectAfterARestart", L"Takes effect after a restart");
        if (!definition.note.empty())
            options.changedNote = Tr("setting." + definition.key + ".note", ToUtf16(definition.note));
        if (definition.preview)
            options.badge = Tr("settings.preview", L"Preview");
        const auto& value = m_editor->Values().Get(definition.key);
        switch (definition.type)
        {
        case SettingType::Bool: options.kind = definition.group.empty() ? L"toggle" : L"tick"; break;
        case SettingType::Int:
        case SettingType::Double:
            options.kind    = L"number";
            options.integer = definition.type == SettingType::Int;
            if (definition.minimum)
                options.minimum = *definition.minimum;
            if (definition.maximum)
                options.maximum = *definition.maximum;
            if (definition.control == Settings::SettingControl::Percent)
            {
                options.kind = L"percent";
                options.minimum *= 100;
                options.maximum *= 100;
            }
            else if (definition.control == Settings::SettingControl::Duration)
            {
                options.kind           = L"duration";
                options.unitsPerSecond = definition.unitsPerSecond;
                for (const auto& preset : definition.presets)
                {
                    options.amounts.push_back(preset.value);
                    options.labels.push_back(Tr("preset." + preset.label, ToUtf16(preset.label)));
                }
                options.labels.push_back(Tr("settings.custom", L"Custom"));
            }
            break;
        case SettingType::Enum:
            options.kind   = L"choice";
            options.values = definition.enumValues;
            for (std::size_t i = 0; i < definition.enumValues.size(); ++i)
                options.labels.push_back(Tr("setting." + definition.key + ".value." + definition.enumValues[i],
                                            ToUtf16(Settings::EnumLabel(definition, i))));
            break;
        case SettingType::String:
        {
            auto choices = NamedChoices(definition);
            if (choices.empty())
            {
                options.kind = L"text";
                break;
            }
            // Built-in and user theme/layout/keymap names, plus the current one if it's gone.
            const std::string current = value.is_string() ? value.get<std::string>() : std::string();
            if (std::find(choices.begin(), choices.end(), current) == choices.end())
                choices.push_back(current);
            const std::wstring empty = definition.key == "profiles.active"
                                           ? Tr("settings.profileAutomatic", L"Automatic")
                                           : Tr("settings.sameAsTheMainLayout", L"Same as the main layout");
            options.kind             = L"choice";
            const Customization::Catalog catalog(Engine::AppDataFolder());
            const auto name = [&](const std::string& choice)
            {
                using Customization::CatalogKind;
                return definition.key == "input.keymap" ? ToUtf16(catalog.DisplayName(CatalogKind::Keymap, choice))
                       : definition.key == "appearance.portraitLayout"
                           ? ToUtf16(catalog.DisplayName(CatalogKind::Layout, choice))
                           : ToUtf16(choice);
            };
            for (const auto& choice : choices)
                options.labels.push_back(choice.empty()                         ? empty
                                         : definition.key != "general.language" ? name(choice)
                                         : choice == "system"
                                             ? Tr("setting.appearance.colorMode.value.system", L"Use Windows setting")
                                             : Common::Localization::NativeName(choice));
            options.values = std::move(choices);
            break;
        }
        case SettingType::StringList: options.kind = L"list"; break;
        }
        options.changed = [this](const std::string& key, Settings::Json changed) { Changed(key, std::move(changed)); };
        options.reset   = [this](const std::string& key) { ResetSetting(key); };
        AddLiveState(m_engine, definition, options);
        auto item = winrt::make_self<Item>(std::move(options));
        item->Load(value);
        item->SetModified(!m_editor->Values().IsDefault(definition.key));
        return item;
    }

    std::vector<std::string> SettingsWindow::NamedChoices(const Settings::SettingDefinition& definition) const
    {
        using Customization::CatalogKind;
        const Customization::Catalog catalog(Engine::AppDataFolder());
        if (definition.key == "appearance.portraitLayout")
        {
            auto names = catalog.Names(CatalogKind::Layout);
            names.insert(names.begin(), ""); // "" = the same layout
            return names;
        }
        if (definition.key == "input.keymap")
            return catalog.Names(CatalogKind::Keymap);
        if (definition.key == "general.language")
        {
            std::vector<std::string> tags{"system"};
            for (const auto& tag :
                 Common::Localization::Available(Engine::CurrentExecutable().parent_path() / L"strings"))
                tags.push_back(tag);
            return tags;
        }
        if (definition.key == "profiles.active")
        {
            std::vector<std::string> names{""}; // "" = Automatic
            Customization::ProfilesDocument document;
            if (const auto text = Settings::ReadTextFile(Engine::AppDataFolder() / L"profiles.json"))
            {
                if (auto parsed = Settings::ParseJson(*text))
                    document = Customization::ParseProfiles(*parsed.value, m_registry);
            }
            for (const auto& profile : document.profiles)
                names.push_back(profile.name);
            return names;
        }
        return {};
    }

    void SettingsWindow::Changed(const std::string& key, Settings::Json value)
    {
        Changed({{key, std::move(value)}});
    }

    void SettingsWindow::Changed(const std::vector<std::pair<std::string, Settings::Json>>& values)
    {
        if (m_building || !m_editor || !m_ui)
            return;
        if (const auto problem = m_editor->SetMany(values))
        {
            m_ui->error.Severity(InfoBarSeverity::Error);
            m_ui->error.Title(Tr("settings2.thatValueCanTBe", L"That value can't be used"));
            m_ui->error.Message(ToUtf16(*problem));
            m_ui->error.IsOpen(true);
            // Put the control back to the saved value, after its own change has finished.
            m_ui->window.DispatcherQueue().TryEnqueue([this] { ReloadItems(); });
            return;
        }
        m_ui->error.IsOpen(false);
        if (const auto& saveError = m_editor->SaveError())
            Notify(false, Tr("settings2.couldnTSaveSettingsJson", L"The settings couldn't be saved"),
                   ToUtf16(*saveError));
        Refresh();
        if (!m_editor->SaveError())
            ShowSaved();
    }

    void SettingsWindow::ResetSetting(const std::string& key)
    {
        ResetSettings({key});
    }

    void SettingsWindow::ResetSettings(const std::vector<std::string>& keys)
    {
        std::vector<std::pair<std::string, Settings::Json>> values;
        for (const auto& key : keys)
        {
            if (const auto* definition = m_registry.Find(key))
                values.emplace_back(key, definition->defaultValue);
        }
        m_editor->SetMany(values);
        ReloadItems();
        ShowSaved();
    }

    // The page's cards show the editor's values again.
    void SettingsWindow::ReloadItems()
    {
        if (!m_ui)
            return;
        for (const auto& card : m_ui->cards)
        {
            if (card.item->HasValue())
                card.item->Load(m_editor->Values().Get(card.item->KeyUtf8()));
            else if (card.item->Reader())
                card.item->Load(card.item->Reader()());
        }
        Refresh();
    }

    // After a change: which cards can be reset, which do nothing now, and what the parts show.
    void SettingsWindow::Refresh()
    {
        if (!m_ui)
            return;
        auto& ui           = *m_ui;
        const auto& values = m_editor->Values();
        ui.shell->RevertLink().Visibility(m_editor->Modified() ? Visibility::Visible : Visibility::Collapsed);
        for (const auto& card : ui.cards)
        {
            auto& item = *card.item;
            if (item.HasValue())
            {
                const auto key    = item.KeyUtf8();
                const bool isSet  = !values.IsDefault(key);
                const auto* about = m_registry.Find(key);
                item.SetModified(isSet);
                // Something already turned on can still be turned off without the hardware.
                item.SetAvailable((!item.Missing() || isSet) &&
                                  (!about || Settings::IsAvailable(m_registry, *about, values)));
            }
            else if (!item.Keys().empty())
            {
                const auto& keys = item.Keys();
                item.SetModified(std::any_of(keys.begin(), keys.end(),
                                             [&](const std::string& key) { return !values.IsDefault(key); }));
                if (item.Kind() == L"group")
                {
                    const auto on = std::count_if(keys.begin(), keys.end(),
                                                  [&](const std::string& key) { return values.GetBool(key); });
                    item.SetStatus(Format(Tr("settings.someOn", L"{0} of {1} on"),
                                          {std::to_wstring(on), std::to_wstring(keys.size())}));
                }
            }
        }
        // By index: following a change can't add parts, but keep this safe if one ever does.
        for (std::size_t i = 0; i < ui.parts.size(); ++i)
        {
            if (const auto refresh = ui.parts[i].refresh)
                refresh();
        }
    }

    void SettingsWindow::ShowSetting(std::string_view key)
    {
        Show();
        const auto* definition = m_registry.Find(key);
        if (!definition || !m_ui)
            return;
        const auto [index, subpage] = Settings::FindPageOf(m_pages, *definition);
        if (index >= m_pages.size())
            return;
        ShowPage(index, subpage);
        if (definition->advanced)
            m_ui->shell->MoreOptions().IsExpanded(true);
        Highlight(std::string(key));
    }

    // Scrolls to a setting and tints its card for a moment, like Windows Settings' search.
    void SettingsWindow::Highlight(const std::string& key)
    {
        auto& ui = *m_ui;
        if (ui.list)
            ui.list->Finish();
        for (const auto& part : ui.parts)
        {
            if (part.key == key)
            {
                ui.scroller.UpdateLayout();
                part.element.StartBringIntoView();
                return;
            }
        }
        // The setting's own card rather than one that includes it.
        const Ui::Card* target = nullptr;
        for (const auto& card : ui.cards)
        {
            if (card.item->IsFor(key) && (!target || card.item->HasValue()))
                target = &card;
        }
        if (!target)
            return;
        if (target->owner)
            target->owner->IsExpanded(true); // it's inside another's card
        ui.scroller.UpdateLayout();
        // The element whose DataContext is the item: a SettingCard, or a tick box's row.
        const auto item = target->item.as<winrt::Windows::Foundation::IUnknown>();
        std::vector<DependencyObject> pending{ui.scroller};
        while (!pending.empty())
        {
            const auto node = pending.back();
            pending.pop_back();
            const auto element = node.try_as<FrameworkElement>();
            const auto card    = node.try_as<winrt::AltTabPlus_UI::SettingCard>();
            if (element && (card || node.try_as<CheckBox>()) && element.DataContext() &&
                element.DataContext().as<winrt::Windows::Foundation::IUnknown>() == item)
            {
                element.StartBringIntoView();
                if (card)
                    card.Flash();
                else
                    node.as<CheckBox>().Focus(FocusState::Keyboard);
                return;
            }
            const int count = Media::VisualTreeHelper::GetChildrenCount(node);
            for (int i = count - 1; i >= 0; --i)
                pending.push_back(Media::VisualTreeHelper::GetChild(node, i));
        }
    }

    // Writes the JSON Schema next to settings.json, links it, and opens the file in the user's
    // editor (VS Code then validates and completes as they type).
    void SettingsWindow::EditAsJson()
    {
        const auto folder = Engine::AppDataFolder();
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        // Schemas for every file kind, so themes, layouts and keymaps opened from here get
        // completion too.
        Input::CommandRegistry commands;
        Input::RegisterBuiltInCommands(commands);
        Customization::WriteSchemas(folder, m_registry, commands);

        const auto settingsPath = folder / L"settings.json";
        Settings::Json document = Settings::Json::object();
        if (const auto text = Settings::ReadTextFile(settingsPath))
        {
            if (auto parsed = Settings::ParseJson(*text); parsed && parsed.value->is_object())
                document = std::move(*parsed.value);
        }
        if (!document.contains("$schema"))
        {
            Settings::Json linked = Settings::Json::object();
            linked["$schema"]     = "./settings.schema.json";
            for (auto it = document.begin(); it != document.end(); ++it)
                linked[it.key()] = it.value();
            if (!linked.contains("version"))
                linked["version"] = 1;
            Settings::WriteTextFileAtomic(settingsPath, Settings::DumpJson(linked));
            LoadEditor(); // so later changes keep the link
        }
        Common::OpenAsUser(settingsPath);
    }

    HWND SettingsWindow::Hwnd() const
    {
        HWND hwnd = nullptr;
        if (m_ui && m_ui->window)
            m_ui->window.as<::IWindowNative>()->get_WindowHandle(&hwnd);
        return hwnd;
    }

    void SettingsWindow::Notify(bool success, const std::wstring& title, const std::wstring& message)
    {
        if (!m_ui)
            return;
        m_ui->error.Severity(success ? InfoBarSeverity::Success : InfoBarSeverity::Error);
        m_ui->error.Title(title);
        m_ui->error.Message(message);
        m_ui->error.IsClosable(true);
        m_ui->error.IsOpen(true);
    }

    void SettingsWindow::ReloadAfterOutsideChange()
    {
        LoadEditor();
        RebuildPages();
    }

    // Marks the menu item whose tag is `tag` (a page's index, or Home) without showing it. Every
    // way of showing a page goes through here, so the menu never marks a page that isn't shown.
    void SettingsWindow::SelectNavItem(int32_t tag)
    {
        if (!m_ui)
            return;
        const bool building = m_building;
        m_building          = true; // just mark it; the caller shows the page
        for (const auto& item : m_ui->nav.MenuItems())
        {
            if (auto navItem = item.try_as<NavigationViewItem>(); navItem && unbox_value<int32_t>(navItem.Tag()) == tag)
                m_ui->nav.SelectedItem(navItem);
        }
        m_building = building;
    }

    void SettingsWindow::SavePlacement()
    {
        if (!m_ui || !m_ui->window)
            return;
        const HWND hwnd = Hwnd();
        WINDOWPLACEMENT placement{sizeof(placement)};
        if (!GetWindowPlacement(hwnd, &placement) || placement.showCmd == SW_SHOWMINIMIZED)
            return;
        Settings::Json json = Settings::Json::object();
        if (const auto text = Settings::ReadTextFile(PlacementPath()))
        {
            if (auto parsed = Settings::ParseJson(*text); parsed && parsed.value->is_object())
                json = *parsed.value;
        }
        const auto& r                                                               = placement.rcNormalPosition;
        json[ToUtf8(MonitorKey(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)))] = {
            {"x", r.left},
            {"y", r.top},
            {"width", r.right - r.left},
            {"height", r.bottom - r.top},
            {"maximized", placement.showCmd == SW_SHOWMAXIMIZED}};
        Settings::WriteTextFileAtomic(PlacementPath(), Settings::DumpJson(json));
    }

    // Back where it was on the monitor the window opens on, if it still fits there.
    void SettingsWindow::RestorePlacement()
    {
        const auto text = Settings::ReadTextFile(PlacementPath());
        if (!text)
            return;
        auto parsed = Settings::ParseJson(*text);
        if (!parsed || !parsed.value->is_object())
            return;
        const HWND hwnd        = Hwnd();
        const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        const auto found       = parsed.value->find(ToUtf8(MonitorKey(monitor)));
        if (found == parsed.value->end() || !found->is_object())
            return;
        RECT r{found->value("x", 0), found->value("y", 0), 0, 0};
        r.right  = r.left + found->value("width", 0);
        r.bottom = r.top + found->value("height", 0);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(monitor, &info);
        RECT visible{};
        if (r.right - r.left < 400 || r.bottom - r.top < 400 || !IntersectRect(&visible, &r, &info.rcWork))
            return;
        WINDOWPLACEMENT placement{sizeof(placement)};
        GetWindowPlacement(hwnd, &placement);
        placement.rcNormalPosition = r;
        placement.showCmd          = found->value("maximized", false) ? SW_SHOWMAXIMIZED : SW_HIDE;
        SetWindowPlacement(hwnd, &placement);
    }

    winrt::Microsoft::UI::Xaml::XamlRoot SettingsWindow::Root() const
    {
        return m_ui && m_ui->window ? m_ui->window.Content().XamlRoot() : nullptr;
    }

    void SettingsWindow::SettingsFolderChanged()
    {
        if (m_folderChanged)
            m_folderChanged();
    }

    void SettingsWindow::SetSetting(const std::string& key, Settings::Json value)
    {
        Changed(key, std::move(value));
    }

    // Builds the page again: scrolled where it was, and what was open still open.
    void SettingsWindow::RedrawPage()
    {
        if (!m_ui)
            return;
        const double offset = m_ui->scroller.VerticalOffset();
        const bool more     = m_ui->shell->MoreOptions().IsExpanded();
        std::set<std::wstring> open;
        for (const auto& card : m_ui->cards)
        {
            if (card.item->IsExpanded())
                open.insert(std::wstring(card.item->Header()));
        }
        if (m_onHome)
            ShowHome();
        else
            ShowPage(m_page, m_subpage);
        for (const auto& card : m_ui->cards)
        {
            if (open.contains(std::wstring(card.item->Header())))
                card.item->IsExpanded(true);
        }
        m_ui->shell->MoreOptions().IsExpanded(more);
        GradualList::FinishAll(); // so there's room to scroll to
        m_ui->scroller.UpdateLayout();
        m_ui->scroller.ChangeView(nullptr, offset, nullptr, true);
    }

    // ---- The card designer: Customise this look > Card --------------------

    void SettingsWindow::OpenLayoutDesigner(const std::string& layout)
    {
        Show();
        if (!m_ui)
            return;
        if (!m_ui->designer)
            m_ui->designerLayout = layout;
        m_customiseTab = kCardTab;
        for (std::size_t i = 0; i < m_pages.size(); ++i)
        {
            if (const auto subpage = SubpageOf(i, kCustomise))
                ShowPage(i, subpage);
        }
    }

    // The designer on the layout in use. It takes the place of the part that scrolls.
    void SettingsWindow::ShowDesigner()
    {
        auto& ui           = *m_ui;
        auto& shell        = *ui.shell;
        const auto current = m_editor->Values().GetString("appearance.layout");
        using View         = winrt::AltTabPlus_UI::implementation::DesignerView;
        // Another layout replaces the designer's, unless it holds unsaved work: then that work is
        // shown, and the user saves or resets it first.
        if (ui.designer && ui.designerLayout != current && !winrt::get_self<View>(ui.designer)->Modified())
            ui.designer = nullptr;
        try
        {
            if (!ui.designer)
            {
                ui.designerLayout = current;
                ui.designer       = winrt::AltTabPlus_UI::DesignerView();
                winrt::get_self<View>(ui.designer)
                    ->Open(
                        m_engine, ui.designerLayout,
                        [this](const std::string& saved)
                        {
                            if (!m_ui)
                                return;
                            m_ui->designerLayout = saved;
                            if (m_editor->Values().GetString("appearance.layout") != saved)
                                Changed("appearance.layout", saved);
                        },
                        [](const std::wstring&) {}, Hwnd());
            }
        }
        catch (const std::exception& e)
        {
            ATP_LOG_ERROR("The card designer couldn't open: {}", e.what());
            ui.designer = nullptr;
        }
        catch (const hresult_error& e)
        {
            ATP_LOG_ERROR("The card designer couldn't open: {}", ToUtf8(e.message()));
            ui.designer = nullptr;
        }
        if (!ui.designer)
        {
            Notify(false, Tr("settings.designerFailed", L"The card designer couldn't open"),
                   Tr("settings.designerFailedDetail", L"The log in the settings folder says why."));
            return;
        }
        ui.scroller.Visibility(Visibility::Collapsed);
        shell.DesignerHost().Child(ui.designer);
        shell.PageColumn().MaxWidth(std::numeric_limits<double>::infinity()); // the title starts where it does
        shell.DesignerHost().Visibility(Visibility::Visible);
        // Navigation folds to icons while designing (the hamburger still opens it), so the
        // canvas gets the room.
        ui.nav.PaneDisplayMode(NavigationViewPaneDisplayMode::LeftCompact);
        ui.nav.IsPaneOpen(false);
        GrowForDesigner();
    }

    // The designer's three columns need more room than a settings page: grow the window (never
    // shrink it, and leave a maximised one alone).
    void SettingsWindow::GrowForDesigner()
    {
        const HWND hwnd = Hwnd();
        if (!hwnd || IsZoomed(hwnd))
            return;
        const double scale = GetDpiForWindow(hwnd) / 96.0;
        RECT r{};
        GetWindowRect(hwnd, &r);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
        const LONG workWidth  = info.rcWork.right - info.rcWork.left;
        const LONG workHeight = info.rcWork.bottom - info.rcWork.top;
        const LONG width =
            std::min<LONG>(workWidth, std::max<LONG>(r.right - r.left, std::lround(kDesignerMinWidth * scale)));
        const LONG height =
            std::min<LONG>(workHeight, std::max<LONG>(r.bottom - r.top, std::lround(kDesignerMinHeight * scale)));
        if (width != r.right - r.left || height != r.bottom - r.top)
        {
            // Keep it on the monitor.
            const LONG x = std::clamp<LONG>(r.left, info.rcWork.left, info.rcWork.right - width);
            const LONG y = std::clamp<LONG>(r.top, info.rcWork.top, info.rcWork.bottom - height);
            m_ui->window.AppWindow().MoveAndResize({x, y, width, height});
        }
    }

    winrt::fire_and_forget SettingsWindow::AskToSaveDesigner()
    {
        if (!m_ui || !m_ui->designer)
            co_return;
        // The prompt is a ContentDialog: it needs the designer in the window.
        if (!DesignerShown())
            OpenLayoutDesigner(m_ui->designerLayout);
        const auto designer = m_ui->designer; // kept alive across the prompt
        if (!co_await winrt::get_self<winrt::AltTabPlus_UI::implementation::DesignerView>(designer)
                 ->ConfirmCloseAsync())
            co_return;
        if (!m_ui)
            co_return;
        m_ui->closing = true;
        m_ui->window.Close();
    }

    winrt::Windows::Foundation::IAsyncOperation<bool> SettingsWindow::SnapshotDesignerAsync(std::wstring path,
                                                                                            bool panel)
    {
        Show();
        if (!m_ui)
            co_return false;
        auto queue = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        OpenLayoutDesigner(m_editor->Values().GetString("appearance.layout"));
        if (!m_ui || !m_ui->designer)
            co_return false;
        if (panel)
            winrt::get_self<winrt::AltTabPlus_UI::implementation::DesignerView>(m_ui->designer)->ShowPanel();
        co_await winrt::resume_after(std::chrono::milliseconds(1200));
        co_await wil::resume_foreground(queue);
        if (!m_ui)
            co_return false;
        // Mica isn't part of the XAML tree: paint the page colour behind the content instead.
        const auto root = m_ui->window.Content().try_as<Controls::Panel>();
        if (root)
        {
            const bool dark = root.ActualTheme() == ElementTheme::Dark;
            root.Background(Media::SolidColorBrush(dark ? Windows::UI::Color{255, 32, 32, 32}
                                                        : Windows::UI::Color{255, 243, 243, 243}));
        }
        co_await winrt::resume_after(std::chrono::milliseconds(200));
        co_await wil::resume_foreground(queue);
        if (!m_ui)
            co_return false;
        const bool saved = co_await SaveElementPngAsync(m_ui->window.Content(), path);
        // Beside it, every control without an accessible name, like --settings-snapshot.
        std::wstring names;
        for (const auto& control : UnnamedControls(m_ui->designer))
            names += control + L'\n';
        if (names.empty())
            names = L"Every control has a name.\n";
        Settings::WriteTextFileAtomic(std::filesystem::path(path + L".names.txt"), ToUtf8(names));
        co_return saved;
    }
}
