#include "pch.h"

#include "FirstRunWindow.h"
#include "SettingsUi.h"

#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Engine/Startup.h"
#include "AltTabPlus.Input/KeyText.h"
#include "AltTabPlus.Settings/ConfigFile.h"
#include "AltTabPlus.Settings/SettingsEditor.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;

namespace AltTabPlus::UI
{
    namespace
    {
        constexpr int kSteps = 3;

        TextBlock Text(const std::wstring& text, double size, int weight, bool secondary = false)
        {
            TextBlock block;
            block.Text(text);
            block.FontSize(size);
            block.FontWeight(Windows::UI::Text::FontWeight{static_cast<uint16_t>(weight)});
            block.TextWrapping(TextWrapping::Wrap);
            if (secondary)
                block.Opacity(0.75);
            return block;
        }

        // Opens settings.json for one change at a time (so each choice is saved at once).
        struct SettingsFile
        {
            Settings::SettingsRegistry registry;
            std::unique_ptr<Settings::ConfigFile> file;
            std::unique_ptr<Settings::SettingsEditor> editor;
            SettingsFile()
            {
                Settings::RegisterCoreSettings(registry);
                Settings::ConfigFile::Options options;
                options.path     = Engine::AppDataFolder() / L"settings.json";
                options.validate = [this](const Settings::Json& document) { return registry.Validate(document); };
                file             = std::make_unique<Settings::ConfigFile>(options);
                editor           = std::make_unique<Settings::SettingsEditor>(registry, *file);
            }
        };
    }

    struct FirstRunWindow::Ui
    {
        Window window{nullptr};
        TextBlock title{nullptr};
        TextBlock progress{nullptr};
        StackPanel body{nullptr};
        Button back{nullptr};
        Button next{nullptr};
    };

    FirstRunWindow::FirstRunWindow(Engine::EngineCore* engine, std::function<void()> openSettings)
        : m_engine(engine), m_openSettings(std::move(openSettings))
    {
    }

    FirstRunWindow::~FirstRunWindow()
    {
        if (m_ui && m_ui->window)
            m_ui->window.Close();
    }

    bool FirstRunWindow::Needed()
    {
        SettingsFile settings;
        return !settings.editor->Values().Get("general.firstRunDone").get<bool>();
    }

    void FirstRunWindow::Set(const char* key, const char* value)
    {
        SettingsFile settings;
        if (const auto problem = settings.editor->Set(key, value))
            ATP_LOG_WARN("First run: {} = {}: {}", key, value, *problem);
    }

    void FirstRunWindow::Finish()
    {
        SettingsFile settings;
        settings.editor->Set("general.firstRunDone", true);
    }

    void FirstRunWindow::Show()
    {
        try
        {
            if (!m_ui)
            {
                m_ui      = std::make_unique<Ui>();
                auto& ui  = *m_ui;
                ui.window = Window();
                ui.window.Title(Tr("firstRun.welcomeToAlttabplus", L"Welcome to AltTab+"));
                ui.window.SystemBackdrop(Media::MicaBackdrop());
                ui.window.Closed(
                    [this](auto&&, auto&&)
                    {
                        Finish(); // closing early still counts: it isn't shown again
                        m_ui.reset();
                    });
                HWND hwnd = nullptr;
                ui.window.as<::IWindowNative>()->get_WindowHandle(&hwnd);
                const double scale = GetDpiForWindow(hwnd) / 96.0;
                ui.window.AppWindow().Resize({static_cast<int32_t>(640 * scale), static_cast<int32_t>(720 * scale)});

                Grid root;
                root.Padding(Thickness{32, 24, 32, 24});
                root.RowSpacing(16);
                for (const bool fill : {false, true, false})
                {
                    RowDefinition row;
                    row.Height(fill ? GridLengthHelper::FromValueAndType(1, GridUnitType::Star)
                                    : GridLengthHelper::Auto());
                    root.RowDefinitions().Append(row);
                }
                StackPanel header;
                header.Spacing(4);
                ui.progress = Text(L"", 12, 400, true);
                ui.title    = Text(L"", 26, 600);
                header.Children().Append(ui.progress);
                header.Children().Append(ui.title);
                root.Children().Append(header);

                ScrollViewer scroll;
                ui.body = StackPanel();
                ui.body.Spacing(12);
                scroll.Content(ui.body);
                Grid::SetRow(scroll, 1);
                root.Children().Append(scroll);

                StackPanel buttons;
                buttons.Orientation(Orientation::Horizontal);
                buttons.Spacing(8);
                buttons.HorizontalAlignment(HorizontalAlignment::Right);
                ui.back = Button();
                ui.back.Content(box_value(Tr("firstRun.back", L"Back")));
                ui.back.Click([this](auto&&, auto&&) { ShowStep(m_step - 1); });
                ui.next = Button();
                ui.next.Style(Application::Current().Resources().Lookup(box_value(L"AccentButtonStyle")).as<Style>());
                ui.next.Click(
                    [this](auto&&, auto&&)
                    {
                        if (m_step + 1 < kSteps)
                        {
                            ShowStep(m_step + 1);
                            return;
                        }
                        Finish();
                        m_ui->window.Close();
                    });
                buttons.Children().Append(ui.back);
                buttons.Children().Append(ui.next);
                Grid::SetRow(buttons, 2);
                root.Children().Append(buttons);

                ::AltTabPlus::UI::ApplyLanguage(root);
                ui.window.Content(root);
                ShowStep(0);
            }
            m_ui->window.Activate();
        }
        catch (const hresult_error& error)
        {
            ATP_LOG_ERROR("First run window failed: {}", ToUtf8(error.message()));
            m_ui.reset();
        }
    }

    void FirstRunWindow::ShowStep(int step)
    {
        if (!m_ui || step < 0 || step >= kSteps)
            return;
        auto& ui = *m_ui;
        m_step   = step;
        ui.body.Children().Clear();
        ui.progress.Text(Common::Localization::Format(Tr("firstRun.stepOf", L"Step {0} of {1}"),
                                                      {std::to_wstring(step + 1), std::to_wstring(kSteps)}));
        ui.back.Visibility(step == 0 ? Visibility::Collapsed : Visibility::Visible);
        ui.next.Content(
            box_value(step + 1 == kSteps ? Tr("firstRun.finish", L"Finish") : Tr("firstRun.next", L"Next")));

        SettingsFile settings;
        const auto& values = settings.editor->Values();

        if (step == 0)
        {
            ui.title.Text(Tr("firstRun.chooseHowItLooks", L"Choose how it looks"));
            ui.body.Children().Append(Text(Tr("firstRun.alttabplusReplacesAltTabPick",
                                              L"AltTab+ replaces Alt+Tab. Pick a layout and a theme; you "
                                              L"can change them, or make your own, in Settings at any time."),
                                           14, 400, true));
            const auto choice =
                [&](const wchar_t* header, const std::vector<Customization::BuiltInFile>& files, const char* key)
            {
                RadioButtons list;
                list.Header(box_value(header));
                const std::string current = values.GetString(key);
                std::vector<std::string> names;
                for (const auto& file : files)
                {
                    std::string display(file.name);
                    if (auto parsed = Settings::ParseJson(file.json))
                        display = parsed.value->value("displayName", display);
                    list.Items().Append(box_value(ToUtf16(display)));
                    names.emplace_back(file.name);
                    if (file.name == current)
                        list.SelectedIndex(static_cast<int32_t>(names.size() - 1));
                }
                list.MaxColumns(2);
                list.SelectionChanged(
                    [this, key, names, list](auto&&, auto&&)
                    {
                        const int index = list.SelectedIndex();
                        if (index >= 0)
                            Set(key, names[static_cast<std::size_t>(index)].c_str());
                    });
                ui.body.Children().Append(list);
            };
            {
                // Looks from installed packages: a theme and a layout together.
                const Customization::Catalog catalog(Engine::AppDataFolder());
                std::vector<Customization::PackagePair> looks;
                RadioButtons list;
                list.Header(box_value(Tr("firstRun.looks", L"Looks from your packages")));
                for (const auto& package : Customization::InstalledPackages(catalog))
                {
                    for (const auto& pair : package.manifest.pairs)
                    {
                        if (!catalog.Exists(Customization::CatalogKind::Theme, pair.theme) ||
                            !catalog.Exists(Customization::CatalogKind::Layout, pair.layout))
                            continue;
                        const std::string name = pair.name.empty() ? package.manifest.name : pair.name;
                        list.Items().Append(box_value(ToUtf16(name)));
                        looks.push_back(pair);
                        if (values.GetString("appearance.theme") == pair.theme &&
                            values.GetString("appearance.layout") == pair.layout)
                            list.SelectedIndex(static_cast<int32_t>(looks.size() - 1));
                    }
                }
                if (!looks.empty())
                {
                    list.MaxColumns(2);
                    list.SelectionChanged(
                        [this, looks, list](auto&&, auto&&)
                        {
                            const int index = list.SelectedIndex();
                            if (index < 0)
                                return;
                            const auto& look = looks[static_cast<std::size_t>(index)];
                            Set("appearance.theme", look.theme.c_str());
                            Set("appearance.layout", look.layout.c_str());
                        });
                    ui.body.Children().Append(list);
                }
            }
            choice(L"Layout", Customization::BuiltInLayouts(), "appearance.layout");
            choice(L"Theme", Customization::BuiltInThemes(), "appearance.theme");
            Button tryIt;
            tryIt.Content(box_value(Tr("firstRun.tryIt", L"Try it")));
            ToolTipService::SetToolTip(tryIt,
                                       box_value(Tr("firstRun.opensTheSwitcherWithYour",
                                                    L"Opens the switcher with your windows; press Esc to close it")));
            tryIt.Click(
                [this](auto&&, auto&&)
                {
                    if (m_engine)
                        m_engine->PostCommand(Input::CommandIds::OpenSticky);
                });
            ui.body.Children().Append(tryIt);
        }
        else if (step == 1)
        {
            ui.title.Text(Tr("firstRun.theShortcuts", L"The shortcuts"));
            ui.body.Children().Append(
                Text(Tr("firstRun.theUsualAltTabWorks", L"The usual Alt+Tab works as before, with more on top:"), 14,
                     400, true));
            struct Row
            {
                const char* keys; // a chord, or "" for typing
                const char* id;
                const wchar_t* what;
            };
            static constexpr Row kShortcuts[] = {
                {"Alt+Tab", "firstRun.key.switch",
                 L"Switch to the last window; keep Alt held and press Tab to go further"},
                {"Alt+Shift+Tab", "firstRun.key.back", L"Go the other way"},
                {"Ctrl+Alt+Tab", "firstRun.key.sticky",
                 L"Open the switcher and keep it open; pick with arrows, Enter or a click"},
                {"", "firstRun.key.type", L"While it's open, type part of a window's or app's name to find it"},
                {"Ctrl+W", "firstRun.key.close", L"Close the selected window (Ctrl+M minimises)"},
                {"Shift+Slash", "firstRun.key.help", L"Show every shortcut while the switcher is open"},
                {"Escape", "firstRun.key.escape", L"Close the switcher without switching"},
            };
            for (const auto& [keys, id, what] : kShortcuts)
            {
                Grid row;
                ColumnDefinition left;
                left.Width(GridLengthHelper::FromPixels(150));
                row.ColumnDefinitions().Append(left);
                row.ColumnDefinitions().Append(ColumnDefinition());
                const auto chord = Input::ParseChord(keys).chord;
                auto key         = Text(std::string_view(id) == "firstRun.key.help" ? std::wstring(L"?")
                                        : chord ? Input::DisplayChord(*chord, GetKeyboardLayout(0))
                                                : Tr("firstRun.type", L"Type"),
                                        14, 600);
                row.Children().Append(key);
                auto text = Text(Tr(id, what), 14, 400);
                Grid::SetColumn(text, 1);
                row.Children().Append(text);
                ui.body.Children().Append(row);
            }
            ui.body.Children().Append(
                Text(Tr("firstRun.everythingCanBeChangedOn",
                        L"Everything can be changed on the Input page in Settings, "
                        L"including hold-key shortcuts like Caps Lock+Tab and shortcuts for your apps."),
                     13, 400, true));
        }
        else
        {
            ui.title.Text(Tr("firstRun.almostDone", L"Almost done"));
            ToggleSwitch start;
            start.Header(box_value(Tr("firstRun.startAlttabplusWhenISign", L"Start AltTab+ when I sign in")));
            start.IsOn(Engine::StartsWithWindows());
            start.Toggled(
                [start](auto&&, auto&&)
                {
                    if (!Engine::SetStartsWithWindows(start.IsOn()))
                        ATP_LOG_WARN("First run: couldn't change Start with Windows");
                });
            ui.body.Children().Append(start);
            ui.body.Children().Append(
                Text(Tr("firstRun.alttabplusLivesInTheNotification",
                        L"AltTab+ lives in the notification area. Click its icon "
                        L"for Settings; right-click to pause it (Windows' own Alt+Tab then works) "
                        L"or quit."),
                     14, 400, true));
            HyperlinkButton settings;
            settings.Content(box_value(Tr("firstRun.openSettingsNow", L"Open Settings now")));
            settings.Click(
                [this](auto&&, auto&&)
                {
                    if (m_openSettings)
                        m_openSettings();
                });
            ui.body.Children().Append(settings);
        }
    }
}
