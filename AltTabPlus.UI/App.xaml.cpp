#include "pch.h"

#include "App.xaml.h"

#include <fstream>

#include <psapi.h>
#include <shellapi.h>
#include <winrt/Microsoft.Windows.Globalization.h>

#include "AltTabPlus.Common/CrashHandler.h"
#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/SingleInstance.h"
#include "AltTabPlus.Common/StartupTask.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Tracing.h"
#include "AltTabPlus.Common/Version.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Engine/Appearance.h"
#include "AltTabPlus.Engine/AutomationServer.h"
#include "AltTabPlus.Engine/SafeMode.h"
#include "AltTabPlus.Engine/Startup.h"
#include "AltTabPlus.Engine/Uninstall.h"
#include "AltTabPlus.Engine/Updates.h"
#include "AltTabPlus.Engine/UserFiles.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Thumbnails/WindowSnapshots.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Settings/FileWatcher.h"
#include "AltTabPlus.Settings/Json.h"
#include "OverlayWindow.xaml.h"
#include "FirstRunWindow.h"
#include "ElementSnapshot.h"
#include "SettingsUi.h"
#include "SettingsWindow.h"
#include "SwitcherPreview.h"
#include "TrayIcon.h"

using namespace winrt;
using ::AltTabPlus::Common::Tr;
using namespace Microsoft::UI::Xaml;

namespace Common     = ::AltTabPlus::Common;
namespace Engine     = ::AltTabPlus::Engine;
namespace Thumbnails = ::AltTabPlus::Thumbnails;

namespace winrt::AltTabPlus_UI::implementation
{
    App::App()
    {
#if defined _DEBUG && !defined DISABLE_XAML_GENERATED_BREAK_ON_UNHANDLED_EXCEPTION
        UnhandledException(
            [](IInspectable const&, UnhandledExceptionEventArgs const& e)
            {
                if (IsDebuggerPresent())
                {
                    auto errorMessage = e.Message();
                    __debugbreak();
                }
            });
#endif
    }

    App::~App()
    {
        Shutdown();
    }

    void App::OnLaunched([[maybe_unused]] LaunchActivatedEventArgs const& e)
    {
        // --uninstall [--remove-settings | --keep-settings]: clean up and exit, before anything
        // starts (so no log file is open). Installers pass one of the flags; otherwise ask.
        if (const std::wstring_view commandLine(GetCommandLineW());
            commandLine.find(L"--uninstall") != std::wstring_view::npos)
        {
            Common::SingleInstance running;
            if (!running.Acquired())
            {
                MessageBoxW(
                    nullptr,
                    Tr("app.uninstallQuitFirst", L"Quit AltTab+ first (right-click its icon in the notification area).")
                        .c_str(),
                    L"AltTab+", MB_OK | MB_ICONWARNING);
                Exit();
                return;
            }
            Engine::UninstallPlan plan;
            plan.localFolder    = Engine::LocalDataFolder();
            plan.settingsFolder = Engine::AppDataFolder();
            const bool quiet    = commandLine.find(L"--remove-settings") != std::wstring_view::npos ||
                                  commandLine.find(L"--keep-settings") != std::wstring_view::npos;
            plan.removeSettings = commandLine.find(L"--remove-settings") != std::wstring_view::npos;
            if (!quiet)
            {
                const int answer =
                    MessageBoxW(nullptr,
                                Common::Localization::Format(
                                    Tr("app.uninstallAsk",
                                       L"Remove your AltTab+ settings, themes, layouts and keymaps too?\n\n{0}"),
                                    {plan.settingsFolder.wstring()})
                                    .c_str(),
                                L"AltTab+", MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2);
                if (answer == IDCANCEL)
                {
                    Exit();
                    return;
                }
                plan.removeSettings = answer == IDYES;
            }
            const auto result = Engine::Uninstall(plan);
            if (!quiet)
            {
                std::wstring message = result.ok ? Tr("app.uninstallDone", L"AltTab+ has been cleaned up.")
                                                 : Tr("app.uninstallProblems", L"Some things couldn't be removed:");
                for (const auto& problem : result.problems)
                    message += L"\n" + Common::ToUtf16(problem);
                MessageBoxW(nullptr, message.c_str(), L"AltTab+",
                            MB_OK | (result.ok ? MB_ICONINFORMATION : MB_ICONWARNING));
            }
            Exit();
            return;
        }

        // The installed app always runs as administrator: started without the rights (the Start
        // menu shortcut), it hands over to its scheduled task, or asks Windows if the task is
        // gone. If the user says no, or their account has no such rights, it runs without.
        const bool installed =
            Common::InstallKindOf(Engine::CurrentExecutable().parent_path()) == Common::InstallKind::Installed;
        if (installed && Common::CurrentRights() == Common::Rights::CanElevate)
        {
            // Only switches that are safe to pass on: any program could have started us.
            const bool settings = std::wstring_view(GetCommandLineW()).find(L"--settings") != std::wstring_view::npos;
            const std::wstring arguments = settings ? L"--settings" : L"";
            if (Common::StartupTask().Run(arguments) || Common::RunElevated(Engine::CurrentExecutable(), arguments))
            {
                Exit();
                return;
            }
        }

        // "Restart normally" starts a new copy before this one has quit: wait for it to go.
        {
            int argc     = 0;
            LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
            for (int i = 1; argv && i + 1 < argc; ++i)
            {
                if (std::wstring_view(argv[i]) == L"--after-pid")
                {
                    if (HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(_wtoi(argv[i + 1]))))
                    {
                        WaitForSingleObject(previous, 10000);
                        CloseHandle(previous);
                    }
                }
            }
            LocalFree(argv);
        }
        m_instance = std::make_unique<Common::SingleInstance>();
        if (!m_instance->Acquired())
        {
            // Started again from the Start menu: show the settings of the copy that's running.
            if (const HWND running = FindWindowW(L"AltTabPlus.TrayWindow", nullptr))
            {
                DWORD pid = 0;
                GetWindowThreadProcessId(running, &pid);
                AllowSetForegroundWindow(pid);
                PostMessageW(running, RegisterWindowMessageW(L"AltTabPlus.OpenSettings"), 0, 0);
                Exit();
                return;
            }
            MessageBoxW(nullptr,
                        Tr("app.alttabplusIsAlreadyRunningLook",
                           L"AltTab+ is already running. Look for its icon in the notification area.")
                            .c_str(),
                        L"AltTab+", MB_OK | MB_ICONINFORMATION);
            Exit();
            return;
        }

        // Logs and crash dumps go where LocalDataFolder says (next to the exe when portable).
        Common::Log::Config logConfig;
        logConfig.directory = Engine::LocalDataFolder() / L"logs";
        Common::Log::Initialize(logConfig);
        Common::Tracing::Register();
        Common::Crash::Config crashConfig;
        crashConfig.directory = Engine::LocalDataFolder() / L"crashes";
        Common::Crash::Install(crashConfig);
        m_started = true;
        ATP_LOG_INFO("AltTabPlus {} starting. Log file: {}", Common::kVersion,
                     Common::ToUtf8(Common::Log::CurrentFile().wstring()));

        ATP_LOG_INFO("Running {}", Common::IsElevated() ? "as administrator" : "without administrator rights");
        Engine::RepairStartup();

        Engine::AppConfig config = Engine::LoadAppConfig();
        Common::Log::SetLevel(config.logLevel);
        Engine::SetAppIdentity(config.appIdentity);
        Common::Localization::SetLanguage(config.language, Engine::CurrentExecutable().parent_path() / L"strings");
        // WinUI's own texts (menus of text boxes, "Close" on dialogs) in the same language.
        try
        {
            if (const std::string tag = ::AltTabPlus::UI::XamlLanguage(); !tag.empty())
                Microsoft::Windows::Globalization::ApplicationLanguages::PrimaryLanguageOverride(
                    hstring(Common::ToUtf16(tag)));
        }
        catch (const hresult_error& error)
        {
            ATP_LOG_WARN("WinUI's language couldn't be set: {}", Common::ToUtf8(error.message()));
        }
        {
            const std::wstring_view commandLine(GetCommandLineW());
            const auto decision = Engine::DecideSafeMode(Engine::CrashTimes(Engine::LocalDataFolder() / L"crashes"),
                                                         std::chrono::system_clock::now(),
                                                         commandLine.find(L"--safe-mode") != std::wstring_view::npos,
                                                         commandLine.find(L"--normal-mode") != std::wstring_view::npos);
            m_safeMode          = decision.on;
            if (m_safeMode)
            {
                ATP_LOG_WARN("Starting in safe mode: {}", decision.reason);
                Engine::ApplySafeMode(config);
            }
        }
        m_activeProfile = config.activeProfile;
        m_chosenProfile = config.chosenProfile;
        m_profiles      = config.profiles;
        m_workspaces    = config.engine.workspaces;
        if (!m_activeProfile.empty())
            ATP_LOG_INFO("Profile: {}", m_activeProfile);
        // Developer switch: let simulated key presses (SendInput) drive the switcher, for
        // scripted UI checks. Never on by default: injected keys could otherwise loop.
        if (!installed &&
            std::wstring_view(GetCommandLineW()).find(L"--accept-injected-input") != std::wstring_view::npos)
        {
            ATP_LOG_WARN("Accepting injected keyboard input (--accept-injected-input)");
            config.engine.input.acceptInjectedInput = true;
        }
        for (const auto& issue : config.issues)
        {
            ATP_LOG_WARN("settings.json {}: {}", issue.path, issue.message);
        }

        m_engine     = std::make_unique<Engine::EngineCore>();
        auto overlay = make<OverlayWindow>();
        m_overlay    = overlay;
        auto* window = get_self<OverlayWindow>(overlay);
        window->Initialize(*m_engine, config.reducedMotion);
        window->SetMouseOptions(config.hoverSelect, config.hoverDelay);
        window->SetShowPerformance(config.showPerformance);
        m_engine->SetOverlayWindow(window->Hwnd());
        // Windows doesn't draw minimised windows, so keep a picture of each window as the user
        // leaves it (the "Snapshots" thread captures; the engine thread only asks).
        m_snapshots = std::make_shared<Thumbnails::WindowSnapshots>(Thumbnails::MakeGraphicsCaptureSnapshotter(),
                                                                    Thumbnails::WindowSnapshots::Options{});
        m_snapshots->SetEnabled(config.lastFramePreviews);
        SetScreenText(config.engine.switcher.search.screenText);
        window->SetSnapshots(m_snapshots);
        m_snapshots->SetArrived([window] { window->PictureArrived(); });
        m_engine->SetPictureHandler(
            [snapshots = m_snapshots](HWND hwnd, Engine::EngineCore::PictureEvent event)
            {
                if (event == Engine::EngineCore::PictureEvent::Keep)
                    snapshots->Request(hwnd);
                else
                    snapshots->Forget(hwnd);
            });
        // The overlay outlives the observer: Quit removes it before releasing the window.
        m_observer = m_engine->AddObserver([window](const Engine::SnapshotPtr&) { window->RequestRender(); });

        if (!m_engine->Start(config.engine))
        {
            ATP_LOG_ERROR("Could not start the engine");
            MessageBoxW(nullptr,
                        Common::Localization::Format(
                            Tr("app.alttabplusCouldnTStartIts",
                               L"AltTab+ couldn't start its keyboard hook. Windows' own Alt+Tab is still working. "
                               L"See the log in {0}."),
                            {logConfig.directory.wstring()})
                            .c_str(),
                        L"AltTab+", MB_OK | MB_ICONERROR);
            Quit();
            return;
        }

        SetAutomation(config.automation);

        ::AltTabPlus::UI::TrayIcon::Callbacks callbacks;
        callbacks.isPaused           = [this] { return m_engine && m_engine->IsPaused(); };
        callbacks.togglePause        = [this] { TogglePause(); };
        callbacks.openSettings       = [this] { OpenSettings(); };
        callbacks.openSettingsFolder = []
        {
            const auto folder = Engine::AppDataFolder();
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            Common::OpenAsUser(folder);
        };
        callbacks.quit                = [this] { Quit(); };
        callbacks.systemColorsChanged = [this] { ReloadSettings(); };
        callbacks.displayChanged      = [this]
        {
            if (m_engine)
                m_engine->PostDisplayChanged();
            CheckProfile(); // profiles can depend on the number of monitors
        };
        callbacks.powerChanged       = [this] { CheckProfile(); };
        callbacks.isSafeMode         = [this] { return m_safeMode; };
        callbacks.restartNormally    = [this] { RestartNormally(); };
        callbacks.canRestartElevated = [] { return Common::CurrentRights() == Common::Rights::CanElevate; };
        callbacks.restartElevated    = [this] { RestartElevated(); };
        callbacks.updateText         = [this]
        {
            return m_updateTag.empty()
                       ? std::wstring()
                       : Common::Localization::Format(m_updateFile.empty()
                                                          ? Tr("tray.updateAvailable", L"Update available: {0}…")
                                                          : Tr("tray.updateReady", L"Install update {0} now"),
                                                      {Common::ToUtf16(m_updateTag)});
        };
        callbacks.openUpdate = [this]
        {
            if (!m_updateFile.empty())
                InstallUpdate();
            else if (!m_updateUrl.empty())
                Common::OpenAsUser(Common::ToUtf16(m_updateUrl));
        };
        callbacks.systemEvent = [this](Engine::SystemEvent event)
        {
            ATP_LOG_INFO("System event {}", static_cast<int>(event));
            if (m_engine)
                m_engine->OnSystemEvent(event);
            if (Engine::PlanFor(event).dropThumbnails && m_overlay)
                get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>())->DropThumbnails();
        };
        callbacks.profileNames = [this]
        {
            std::vector<std::string> names;
            for (const auto& profile : m_profiles.profiles)
                names.push_back(profile.name);
            return names;
        };
        callbacks.chosenProfile = [this] { return m_chosenProfile; };
        callbacks.activeProfile = [this] { return m_activeProfile; };
        callbacks.chooseProfile = [this](const std::string& name) { ChooseProfile(name); };
        callbacks.workspaces    = [this]
        {
            std::vector<std::pair<std::string, std::string>> items;
            for (const auto& workspace : m_workspaces)
                items.emplace_back(workspace.name, workspace.displayName);
            return items;
        };
        callbacks.saveWorkspace = [this]
        {
            if (m_engine)
                m_engine->SaveWorkspace();
        };
        callbacks.restoreWorkspace = [this](const std::string& name)
        {
            if (m_engine)
                m_engine->RestoreWorkspace(name);
        };
        m_tray = std::make_unique<::AltTabPlus::UI::TrayIcon>(std::move(callbacks));
        // profile.next and profile.set:<name> shortcuts (engine thread → here).
        m_engine->SetProfileHandler(
            [queue = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread()](const std::string& profile)
            {
                queue.TryEnqueue(
                    [profile]
                    {
                        if (!s_app)
                            return;
                        if (profile.empty())
                            s_app->NextProfile();
                        else
                            s_app->ChooseProfile(profile == "auto" ? std::string() : profile);
                    });
            });
        UpdateTooltip();

        s_app         = this;
        m_adminNotice = config.adminNotice && Common::CurrentRights() == Common::Rights::CanElevate;
        StartWatching();
        ScheduleProfileChecks();
        // Startup budget: process start to hooked, overlay ready and watching.
        {
            FILETIME created{}, exited{}, kernel{}, user{};
            GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
            FILETIME now{};
            GetSystemTimeAsFileTime(&now);
            const auto ticks = [](const FILETIME& t)
            { return (static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
            ATP_LOG_INFO("Ready in {} ms", (ticks(now) - ticks(created)) / 10000);
        }

        // Developer switch: --snapshot <file.png> [--search <text>] [--commands a,b] opens the switcher
        // (sticky), optionally searches and runs commands (window.mark,switcher.next), saves what the overlay shows,
        // closes it and quits. With --frames <n>, a carousel's movement after the last command is saved too, a
        // picture every 1/60 s (<file>-00.png ...). Lets scripts check layouts, themes and search without a keyboard or
        // even an unlocked screen.
        int argc     = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring snapshotPath;
        std::wstring searchText;
        std::string snapshotCommands;
        int snapshotFrames = 0;
        std::wstring benchmarkPath;
        std::string benchmarkLayouts; // "a,b,c": these layouts (built-in or user files) instead of the built-ins
        std::wstring soakPath;
        int soakMinutes = 0;
        std::wstring settingsSnapshot;
        int settingsWidth = 1000;
        std::wstring settingsTheme;
        std::wstring designerSnapshot;
        bool designerPanel = false;
        std::wstring previewSnapshot;
        // The installed app runs as administrator and any program can start it, so there the
        // switches that write files where they're told do nothing.
        const int developerArgc = installed ? 0 : argc;
        for (int i = 1; argv && i < developerArgc; ++i)
        {
            if (std::wstring_view(argv[i]) == L"--designer-panel")
                designerPanel = true;
        }
        for (int i = 1; argv && i + 1 < developerArgc; ++i)
        {
            if (std::wstring_view(argv[i]) == L"--designer-snapshot")
                designerSnapshot = argv[i + 1];
            if (std::wstring_view(argv[i]) == L"--preview-snapshot")
                previewSnapshot = argv[i + 1];
            if (std::wstring_view(argv[i]) == L"--benchmark")
                benchmarkPath = argv[i + 1];
            if (std::wstring_view(argv[i]) == L"--benchmark-layouts")
                benchmarkLayouts = ::AltTabPlus::Common::ToUtf8(argv[i + 1]);
            if (std::wstring_view(argv[i]) == L"--soak" && i + 2 < argc)
            {
                soakMinutes = _wtoi(argv[i + 1]);
                soakPath    = argv[i + 2];
            }
            if (std::wstring_view(argv[i]) == L"--snapshot")
                snapshotPath = argv[i + 1];
            if (std::wstring_view(argv[i]) == L"--settings-snapshot")
                settingsSnapshot = argv[i + 1];
            if (std::wstring_view(argv[i]) == L"--width")
                settingsWidth = _wtoi(argv[i + 1]);
            if (std::wstring_view(argv[i]) == L"--theme")
                settingsTheme = argv[i + 1];
            else if (std::wstring_view(argv[i]) == L"--search")
                searchText = argv[i + 1];
            else if (std::wstring_view(argv[i]) == L"--commands")
                snapshotCommands = ::AltTabPlus::Common::ToUtf8(argv[i + 1]);
            else if (std::wstring_view(argv[i]) == L"--frames")
                snapshotFrames = std::clamp(_wtoi(argv[i + 1]), 0, 200);
        }
        // --settings opens the settings window (e.g. from a Start menu shortcut).
        for (int i = 1; argv && i < argc; ++i)
        {
            if (std::wstring_view(argv[i]) == L"--settings")
                OpenSettings();
        }
        LocalFree(argv);
        // A weekly look for a newer release (not for scripted runs).
        if (!settingsSnapshot.empty() || !designerSnapshot.empty() || !previewSnapshot.empty())
            snapshotPath = L"-"; // a scripted run: no update check or first-run window either
        m_autoUpdate = config.autoUpdate;
        if (config.checkForUpdates && snapshotPath.empty() && benchmarkPath.empty() && soakPath.empty())
            CheckForUpdates();

        // First start: the welcome steps (not for scripted snapshot runs).
        if (snapshotPath.empty() && benchmarkPath.empty() && soakPath.empty() &&
            ::AltTabPlus::UI::FirstRunWindow::Needed())
        {
            m_firstRun = std::make_unique<::AltTabPlus::UI::FirstRunWindow>(m_engine.get(), [this] { OpenSettings(); });
            m_firstRun->Show();
        }
        if (!benchmarkPath.empty())
        {
            BenchmarkAndQuit(std::move(benchmarkPath), std::move(benchmarkLayouts));
        }
        else if (!soakPath.empty() && soakMinutes > 0)
        {
            SoakAndQuit(soakMinutes, std::move(soakPath));
        }
        else if (!previewSnapshot.empty())
        {
            PreviewSnapshotAndQuit(std::move(previewSnapshot), settingsWidth == 1000 ? 720 : settingsWidth);
        }
        else if (!designerSnapshot.empty())
        {
            DesignerSnapshotAndQuit(std::move(designerSnapshot), designerPanel);
        }
        else if (!settingsSnapshot.empty())
        {
            SettingsSnapshotAndQuit(std::move(settingsSnapshot), settingsWidth, std::move(settingsTheme));
        }
        else if (!snapshotPath.empty())
        {
            SnapshotAndQuit(std::move(snapshotPath), std::move(searchText), std::move(snapshotCommands),
                            snapshotFrames);
        }
    }

    // Edits to settings.json or to theme/layout/keymap files apply straight away. Called again
    // when the settings folder moves.
    void App::StartWatching()
    {
        m_watcher         = std::make_unique<::AltTabPlus::Settings::FileWatcher>();
        auto queue        = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        const auto folder = Engine::AppDataFolder();
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        const bool watching =
            m_watcher->Start(folder,
                             [queue, folder, weak = get_weak()](const std::vector<std::filesystem::path>& changed)
                             {
                                 // Ignore the log and crash folders, which change all the time. (Never
                                 // log from here: the log file is in this folder, so it would loop.)
                                 const bool relevant = std::any_of(
                                     changed.begin(), changed.end(), [&folder](const std::filesystem::path& path)
                                     { return path == folder || Engine::IsWatchedUserFile(folder, path); });
                                 if (relevant)
                                 {
                                     queue.TryEnqueue(
                                         [weak]
                                         {
                                             if (auto self = weak.get())
                                                 self->ReloadSettings();
                                         });
                                 }
                             });

        if (!watching)
        {
            ATP_LOG_WARN("Not watching {} for changes", Common::ToUtf8(folder.wstring()));
        }
    }

    // Makes `name` the chosen profile ("" = automatic) in settings.json; the reload follows.
    void App::ChooseProfile(const std::string& name)
    {
        const auto path                   = Engine::AppDataFolder() / L"settings.json";
        ::AltTabPlus::Settings::Json json = ::AltTabPlus::Settings::Json::object();
        if (const auto text = ::AltTabPlus::Settings::ReadTextFile(path))
        {
            if (auto parsed = ::AltTabPlus::Settings::ParseJson(*text); parsed && parsed.value->is_object())
                json = *parsed.value;
        }
        if (!json.contains("profiles") || !json["profiles"].is_object())
            json["profiles"] = ::AltTabPlus::Settings::Json::object();
        json["profiles"]["active"] = name;
        std::string error;
        if (!::AltTabPlus::Settings::WriteTextFileAtomic(path, ::AltTabPlus::Settings::DumpJson(json), &error))
        {
            ATP_LOG_WARN("Couldn't choose profile {}: {}", name, error);
            return;
        }
        ATP_LOG_INFO("Profile chosen: {}", name.empty() ? "automatic" : name);
        ReloadSettings();
    }

    // profile.next: automatic, then each profile in turn.
    void App::NextProfile()
    {
        std::vector<std::string> order = {std::string()};
        for (const auto& profile : m_profiles.profiles)
            order.push_back(profile.name);
        auto at = std::find(order.begin(), order.end(), m_chosenProfile);
        at      = at == order.end() || at + 1 == order.end() ? order.begin() : at + 1;
        ChooseProfile(*at);
    }

    void App::CheckProfile()
    {
        if (!m_engine || m_quitting)
            return;
        const auto* profile =
            ::AltTabPlus::Customization::ChooseProfile(m_profiles, Engine::QuerySystemConditions(), m_chosenProfile);
        if ((profile ? profile->name : std::string()) != m_activeProfile)
            ReloadSettings();
        else
            ScheduleProfileChecks();
    }

    // No polling: a one-shot timer for the next time a profile's time window starts or ends, and
    // a foreground hook only while some profile depends on the app in front or being busy.
    void App::ScheduleProfileChecks()
    {
        const auto boundaries = ::AltTabPlus::Customization::TimeBoundaries(m_profiles);
        if (m_profileTimer)
            m_profileTimer.Stop();
        if (!boundaries.empty() && m_chosenProfile.empty())
        {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            const int minute = now.wHour * 60 + now.wMinute;
            int wait         = 24 * 60;
            for (const int boundary : boundaries)
            {
                const int until = (boundary - minute + 24 * 60) % (24 * 60);
                if (until > 0)
                    wait = std::min(wait, until);
            }
            if (!m_profileTimer)
            {
                m_profileTimer = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
                m_profileTimer.IsRepeating(false);
                m_profileTimer.Tick(
                    [weak = get_weak()](auto&&, auto&&)
                    {
                        if (auto self = weak.get())
                            self->CheckProfile();
                    });
            }
            m_profileTimer.Interval(std::chrono::seconds(wait * 60 - now.wSecond + 1));
            m_profileTimer.Start();
        }

        const bool watchForeground =
            m_adminNotice ||
            (m_chosenProfile.empty() &&
             (::AltTabPlus::Customization::UsesForegroundApp(m_profiles) ||
              std::any_of(m_profiles.profiles.begin(), m_profiles.profiles.end(),
                          [](const ::AltTabPlus::Customization::Profile& p) { return p.when && p.when->busy; })));
        if (watchForeground && !m_foregroundHook)
        {
            s_app            = this;
            m_foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                               &App::OnForegroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
        }
        else if (!watchForeground && m_foregroundHook)
        {
            UnhookWinEvent(m_foregroundHook);
            m_foregroundHook = nullptr;
        }
    }

    void CALLBACK App::OnForegroundChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
    {
        if (!s_app)
            return;
        s_app->CheckElevatedForeground();
        s_app->CheckProfile();
    }

    void App::CheckElevatedForeground()
    {
        if (!m_adminNotice || !m_tray)
            return;
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (!pid || pid == GetCurrentProcessId() || !Common::IsProcessElevated(pid))
            return;
        m_adminNotice = false; // once is enough
        m_tray->Notify(Tr("app.adminNotice.title", L"Windows' own Alt+Tab is in charge here"),
                       Tr("app.adminNotice.text", L"The window in front runs as administrator, so AltTab+ can't see "
                                                  L"its keys. Click to restart AltTab+ as administrator."),
                       [this] { RestartElevated(); });
    }

    bool App::RestartElevated()
    {
        if (!Common::RunElevated(Engine::CurrentExecutable(), L"--after-pid " + std::to_wstring(GetCurrentProcessId())))
            return false; // the user said no
        Quit();
        return true;
    }

    // Leaves safe mode: starts a normal copy (which waits for this one to exit), then quits.
    void App::RestartNormally()
    {
        const std::wstring arguments = L"--normal-mode --after-pid " + std::to_wstring(GetCurrentProcessId());
        const auto exe               = Engine::CurrentExecutable();
        if (reinterpret_cast<INT_PTR>(
                ShellExecuteW(nullptr, L"open", exe.c_str(), arguments.c_str(), nullptr, SW_SHOWNORMAL)) <= 32)
        {
            ATP_LOG_ERROR("Couldn't restart AltTabPlus");
            return;
        }
        Quit();
    }

    // Off the UI thread: the request can take a few seconds. The last check's time is kept with
    // the logs (LocalDataFolder), so it's per PC even when settings sync.
    fire_and_forget App::CheckForUpdates(std::function<void(std::wstring)> answer)
    {
        auto strong     = get_strong();
        auto queue      = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        const auto file = Engine::LocalDataFolder() / L"last-update-check.txt";
        std::optional<std::chrono::system_clock::time_point> last;
        if (std::ifstream in(file); in)
        {
            long long seconds = 0;
            if (in >> seconds)
                last = std::chrono::system_clock::time_point(std::chrono::seconds(seconds));
        }
        const auto now = std::chrono::system_clock::now();
        // The app runs for weeks: look again when the next check is due.
        const bool due = Engine::UpdateCheckDue(last, now);
        ScheduleUpdateCheck(due ? Engine::kUpdateCheckInterval : Engine::kUpdateCheckInterval - (now - *last));
        if (!due && !answer)
            co_return;
        // Only the installed app can replace itself: it has the rights, and its folder is one
        // only administrators can write to.
        const auto exeFolder = Engine::CurrentExecutable().parent_path();
        const bool install =
            m_autoUpdate && Common::IsElevated() && Common::InstallKindOf(exeFolder) == Common::InstallKind::Installed;
        co_await winrt::resume_background();
        const auto release = Engine::FindNewerRelease(Common::kVersion);
        std::optional<std::filesystem::path> setup;
        if (release && install)
            setup = Engine::DownloadUpdate(*release, Engine::UpdateKey(), exeFolder / L"update");
        std::ofstream(file) << std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
        co_await wil::resume_foreground(queue);
        if (release && !m_quitting)
        {
            m_updateTag = release->tag;
            m_updateUrl = release->url;
            if (setup)
            {
                m_updateFile = *setup;
                InstallUpdateWhenIdle();
            }
        }
        if (answer && !m_quitting)
        {
            const auto version = Common::ToUtf16(release ? release->tag : std::string());
            answer(!release ? Tr("about.noUpdate", L"No newer version was found.")
                   : setup
                       ? Common::Localization::Format(
                             Tr("about.updateReady", L"{0} is downloaded and is installed once you're away. To do it "
                                                     L"now, right-click the icon in the notification area."),
                             {version})
                       : Common::Localization::Format(
                             Tr("about.updateFound", L"{0} is out. Release notes below has the download."), {version}));
        }
    }

    void App::ScheduleUpdateCheck(std::chrono::system_clock::duration wait)
    {
        if (!m_updateTimer)
        {
            m_updateTimer = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
            m_updateTimer.IsRepeating(false);
            m_updateTimer.Tick(
                [weak = get_weak()](auto&&, auto&&)
                {
                    const auto self = weak.get();
                    if (!self || self->m_quitting)
                        return;
                    if (!self->m_updateFile.empty())
                        self->InstallUpdateWhenIdle();
                    else if (Engine::LoadAppConfig().checkForUpdates)
                        self->CheckForUpdates();
                });
        }
        m_updateTimer.Interval(std::chrono::duration_cast<Windows::Foundation::TimeSpan>(wait) +
                               std::chrono::seconds(1));
        m_updateTimer.Start();
    }

    // No polling: one timer, set for when the PC could first have been idle for long enough.
    void App::InstallUpdateWhenIdle()
    {
        LASTINPUTINFO input{sizeof(input)};
        GetLastInputInfo(&input);
        const auto wait = Engine::UpdateWait(std::chrono::milliseconds(GetTickCount() - input.dwTime));
        if (wait.count() > 0)
            ScheduleUpdateCheck(wait);
        else
            InstallUpdate();
    }

    void App::InstallUpdate()
    {
        ATP_LOG_INFO("Installing the update {}", m_updateTag);
        // Setup asks this copy to quit, replaces it and starts the new one.
        std::wstring command = L"\"" + m_updateFile.wstring() + L"\" --quiet";
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(m_updateFile.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                           &process))
        {
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
        }
        else
        {
            ATP_LOG_ERROR("Couldn't start the update (error {})", GetLastError());
        }
        m_updateFile.clear(); // tried: from here the menu opens the release page
    }

    void App::OpenSettings()
    {
        if (!m_settings)
        {
            m_settings = std::make_unique<::AltTabPlus::UI::SettingsWindow>(m_engine.get(),
                                                                            [this]
                                                                            {
                                                                                // The settings folder moved: watch the
                                                                                // new one and load its settings.
                                                                                StartWatching();
                                                                                ReloadSettings();
                                                                            });
        }
        m_settings->SetUpdateCheck([this](std::function<void(std::wstring)> answer)
                                   { CheckForUpdates(std::move(answer)); });
        m_settings->SetRestartElevated([this] { RestartElevated(); });
        m_settings->SetDiagnosticsProvider(
            [this]
            {
                ::AltTabPlus::Settings::Json json;
                json["version"]  = std::string(Common::kVersion);
                json["profile"]  = m_activeProfile;
                json["safeMode"] = m_safeMode;
                auto frames      = ::AltTabPlus::Settings::Json::array();
                if (m_overlay)
                {
                    for (const auto& frame :
                         get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>())->RecentFrames())
                    {
                        frames.push_back({{"layout", frame.layout},
                                          {"ms", frame.fromDue.count() / 1000.0},
                                          {"windows", frame.windows}});
                    }
                }
                json["firstFrames"] = frames;
                return json;
            });
        m_settings->Show();
    }

    // Developer switch --settings-snapshot <folder> [--width N] [--theme light|dark]: saves every
    // settings page as a PNG and lists controls without an accessible name, then quits.
    fire_and_forget App::SettingsSnapshotAndQuit(std::wstring folder, int width, std::wstring theme)
    {
        auto strong = get_strong();
        OpenSettings();
        co_await m_settings->SnapshotPagesAsync(folder, width, theme);
        ATP_LOG_INFO("Settings snapshots saved to {}", Common::ToUtf8(folder));
        Quit();
    }

    // Developer switch --designer-snapshot <file.png> [--designer-panel]: opens the settings
    // window's layout designer page on the current layout, saves the window as a PNG and quits.
    fire_and_forget App::DesignerSnapshotAndQuit(std::wstring path, bool panel)
    {
        auto strong = get_strong();
        OpenSettings();
        const bool ok = co_await m_settings->SnapshotDesignerAsync(path, panel);
        ATP_LOG_INFO("Designer snapshot {} {}", ok ? "saved to" : "FAILED for", Common::ToUtf8(path));
        Quit();
    }

    // Developer switch --preview-snapshot <file.png> [--width N]: the current theme and layout
    // drawn over the made-up sample windows (the editors' inline preview), as a PNG, then quits.
    // Used for gallery previews, so they never show the windows of
    // the PC that made them.
    fire_and_forget App::PreviewSnapshotAndQuit(std::wstring path, int width)
    {
        auto strong       = get_strong();
        const auto config = ::AltTabPlus::Engine::LoadAppConfig();
        const ::AltTabPlus::Customization::Catalog catalog(::AltTabPlus::Engine::AppDataFolder());
        const auto theme   = catalog.LoadTheme(config.engine.themeName);
        const bool dark    = theme.mode == "dark"    ? true
                             : theme.mode == "light" ? false
                                                     : ::AltTabPlus::Engine::AppsUseDarkMode();
        const auto preview = ::AltTabPlus::UI::SwitcherPreview(
            catalog.LoadLayout(config.engine.layoutName),
            ::AltTabPlus::Customization::ResolveTheme(theme, dark, ::AltTabPlus::Customization::QuerySystemColors()),
            width);
        Microsoft::UI::Xaml::Controls::Grid host;
        host.Children().Append(preview);
        Microsoft::UI::Xaml::Window window;
        window.Content(host);
        window.AppWindow().Resize({width + 80, 900});
        window.Activate();
        auto queue = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        co_await winrt::resume_after(std::chrono::milliseconds(800));
        co_await wil::resume_foreground(queue);
        const bool ok = co_await ::AltTabPlus::UI::SaveElementPngAsync(preview, path);
        ATP_LOG_INFO("Preview snapshot {} {}", ok ? "saved to" : "FAILED for", Common::ToUtf8(path));
        window.Close();
        Quit();
    }

    fire_and_forget App::SnapshotAndQuit(std::wstring path, std::wstring search, std::string commands, int frames)
    {
        auto strong = get_strong();
        auto queue  = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        // The windows' first pictures (taken at startup), so layouts with "quality": "snapshot"
        // show them.
        if (m_snapshots)
        {
            auto snapshots = m_snapshots;
            co_await winrt::resume_background();
            snapshots->Flush();
            co_await wil::resume_foreground(queue);
        }
        m_engine->Pause(); // whoever is at the keyboard goes on typing where they were
        m_engine->PostCommand(::AltTabPlus::Input::CommandIds::OpenSticky);
        if (!search.empty())
        {
            m_engine->PostSearchText(search);
        }
        auto* window = get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>());
        for (std::size_t start = 0; start < commands.size();)
        {
            const auto end = std::min(commands.find(',', start), commands.size());
            if (frames > 0 && end == commands.size())
            {
                co_await winrt::resume_after(std::chrono::milliseconds(1500));
                co_await wil::resume_foreground(queue);
                window->HoldMotion();
            }
            if (const std::string command = commands.substr(start, end - start); command == "wait")
            {
                // For what arrives after the switcher opens, such as tabs.
                co_await winrt::resume_after(std::chrono::milliseconds(1000));
                co_await wil::resume_foreground(queue);
            }
            else
                m_engine->PostCommand(command);
            start = end + 1;
        }
        // Give the engine time to publish and the overlay to lay out and draw.
        co_await winrt::resume_after(std::chrono::milliseconds(1500));
        co_await wil::resume_foreground(queue);
        for (int i = 0; i < frames; ++i)
        {
            std::filesystem::path file(path);
            file.replace_filename(std::format(L"{}-{:02}{}", file.stem().wstring(), i, file.extension().wstring()));
            co_await window->SaveSnapshotAsync(file.wstring());
            if (!window->AdvanceMotion(1000.0 / 60))
                break;
        }
        const bool ok = co_await window->SaveSnapshotAsync(path);
        ATP_LOG_INFO("Snapshot {} {}", ok ? "saved to" : "FAILED for", Common::ToUtf8(path));
        m_engine->PostCommand(::AltTabPlus::Input::CommandIds::Cancel);
        co_await winrt::resume_after(std::chrono::milliseconds(200));
        co_await wil::resume_foreground(queue);
        Quit();
    }

    // Developer switch --benchmark <report.md>: opens the switcher repeatedly with every built-in
    // layout and theme and records the time to the overlay's first frame,
    // then quits. Uses the real windows on screen. `layoutList` ("a,b,c") measures those layouts
    // instead, e.g. user files such as layout v2 templates.
    fire_and_forget App::BenchmarkAndQuit(std::wstring path, std::string layoutList)
    {
        std::vector<std::string> layouts;
        for (std::size_t start = 0; start < layoutList.size();)
        {
            const auto end = std::min(layoutList.find(',', start), layoutList.size());
            if (end > start)
                layouts.push_back(layoutList.substr(start, end - start));
            start = end + 1;
        }
        if (layouts.empty())
        {
            for (const auto& layout : ::AltTabPlus::Customization::BuiltInLayouts())
                layouts.emplace_back(layout.name);
        }
        auto strong  = get_strong();
        auto queue   = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        auto* window = get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>());
        auto timings = std::make_shared<std::vector<OverlayWindow::FrameTiming>>();
        window->SetFrameObserver([timings](const OverlayWindow::FrameTiming& t) { timings->push_back(t); });
        constexpr int kRuns = 7;

        const auto ms = [](std::chrono::microseconds us) { return us.count() / 1000.0; };
        std::string report =
            "# AltTabPlus first-frame benchmark\n\n"
            "Time from the switcher being due to show to its first composed frame "
            "(budget: 33 ms p95, 16 ms for Search List, 50 ms for Preview Wall), and from "
            "opening (includes the show delay and timer lateness). " +
            std::to_string(kRuns) +
            " runs each; the first run of each layout is a warm-up and "
            "isn't counted.\n\n| Layout | Theme | Windows | p50 ms | p95 ms | max ms | build ms | from open p50 ms |\n"
            "|---|---|---|---|---|---|---|---|\n";
        for (const auto& layout : layouts)
        {
            for (const auto& theme : ::AltTabPlus::Customization::BuiltInThemes())
            {
                m_engine->ReloadAppearance(layout, std::string(theme.name), std::nullopt);
                co_await winrt::resume_after(std::chrono::milliseconds(400));
                co_await wil::resume_foreground(queue);
                timings->clear();
                for (int run = 0; run < kRuns; ++run)
                {
                    m_engine->PostCommand(::AltTabPlus::Input::CommandIds::OpenSticky);
                    co_await winrt::resume_after(std::chrono::milliseconds(450));
                    co_await wil::resume_foreground(queue);
                    m_engine->PostCommand(::AltTabPlus::Input::CommandIds::Cancel);
                    co_await winrt::resume_after(std::chrono::milliseconds(200));
                    co_await wil::resume_foreground(queue);
                }
                if (timings->size() > 1)
                    timings->erase(timings->begin()); // warm-up
                std::vector<double> due, open, build;
                for (const auto& t : *timings)
                {
                    due.push_back(ms(t.fromDue));
                    open.push_back(ms(t.fromOpen));
                    build.push_back(ms(t.render));
                }
                const auto pct = [](std::vector<double> v, double p)
                {
                    if (v.empty())
                        return 0.0;
                    std::sort(v.begin(), v.end());
                    return v[std::min(v.size() - 1, static_cast<std::size_t>(p * (v.size() - 1) + 0.5))];
                };
                char row[256];
                snprintf(row, sizeof(row), "| %s | %s | %zu | %.1f | %.1f | %.1f | %.1f | %.1f |\n", layout.c_str(),
                         std::string(theme.name).c_str(), timings->empty() ? 0 : timings->back().windows, pct(due, 0.5),
                         pct(due, 0.95), pct(due, 1.0), pct(build, 0.5), pct(open, 0.5));
                report += row;
                ATP_LOG_INFO("Benchmark {} / {}: p95 {:.1f} ms", layout, theme.name, pct(due, 0.95));
            }
        }
        window->SetFrameObserver(nullptr);

        // Idle cost once hidden (0 % CPU, a video background's decoder must be gone): the
        // process's CPU time over 10 s, starting 3 s after the last hide.
        co_await winrt::resume_after(std::chrono::seconds(3));
        const auto cpuTime = []
        {
            FILETIME created{}, exited{}, kernel{}, user{};
            GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
            const auto value = [](FILETIME t) { return (std::uint64_t{t.dwHighDateTime} << 32) | t.dwLowDateTime; };
            return value(kernel) + value(user); // 100 ns units
        };
        const auto before = cpuTime();
        co_await winrt::resume_after(std::chrono::seconds(10));
        const double idleMs = static_cast<double>(cpuTime() - before) / 10000.0;
        co_await wil::resume_foreground(queue);
        char idle[160];
        snprintf(idle, sizeof(idle), "\nIdle after hiding: %.1f ms of CPU time in 10 s (%.2f %%).\n", idleMs,
                 idleMs / 100.0);
        report += idle;
        ATP_LOG_INFO("Benchmark idle CPU: {:.1f} ms in 10 s", idleMs);

        std::error_code ignored;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ignored);
        std::ofstream(std::filesystem::path(path), std::ios::binary) << report;
        ATP_LOG_INFO("Benchmark written to {}", Common::ToUtf8(path));
        Quit();
    }

    // Developer switch --soak <minutes> <report.csv>: opens, steps
    // through and closes the switcher over and over, changing layout and theme every few rounds,
    // and records handles, GDI and USER objects and private memory once a minute. A leak shows as
    // a steady climb; the last line of the report is the change per hour after the first ten
    // minutes (warm-up: caches filling).
    fire_and_forget App::SoakAndQuit(int minutes, std::wstring path)
    {
        auto strong         = get_strong();
        auto queue          = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        const auto start    = std::chrono::steady_clock::now();
        const auto end      = start + std::chrono::minutes(minutes);
        auto nextSample     = start;
        const auto& layouts = ::AltTabPlus::Customization::BuiltInLayouts();
        const auto& themes  = ::AltTabPlus::Customization::BuiltInThemes();
        struct Sample
        {
            double minute;
            DWORD handles, gdi, user;
            double privateMb;
        };
        std::vector<Sample> samples;
        std::uint64_t rounds = 0;
        const auto measure   = [&]
        {
            PROCESS_MEMORY_COUNTERS_EX memory{};
            memory.cb = sizeof(memory);
            GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                                 sizeof(memory));
            DWORD handles = 0;
            GetProcessHandleCount(GetCurrentProcess(), &handles);
            const double minute =
                std::chrono::duration<double, std::ratio<60>>(std::chrono::steady_clock::now() - start).count();
            samples.push_back({minute, handles, GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS),
                               GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS),
                               memory.PrivateUsage / (1024.0 * 1024.0)});
        };
        while (std::chrono::steady_clock::now() < end && !m_quitting)
        {
            if (std::chrono::steady_clock::now() >= nextSample)
            {
                measure();
                nextSample += std::chrono::minutes(1);
            }
            if (rounds % 20 == 0)
            {
                const auto& layout = layouts[(rounds / 20) % layouts.size()];
                const auto& theme  = themes[(rounds / 20 / layouts.size()) % themes.size()];
                m_engine->ReloadAppearance(std::string(layout.name), std::string(theme.name), std::nullopt);
            }
            m_engine->PostCommand(::AltTabPlus::Input::CommandIds::OpenSticky);
            co_await winrt::resume_after(std::chrono::milliseconds(250));
            for (int step = 0; step < 3; ++step)
            {
                m_engine->PostCommand(::AltTabPlus::Input::CommandIds::Next);
                co_await winrt::resume_after(std::chrono::milliseconds(40));
            }
            m_engine->PostCommand(::AltTabPlus::Input::CommandIds::Cancel);
            co_await winrt::resume_after(std::chrono::milliseconds(150));
            co_await wil::resume_foreground(queue);
            ++rounds;
        }
        measure();

        std::string csv = "minute,handles,gdi,user,private_mb\n";
        for (const auto& s : samples)
        {
            char line[128];
            snprintf(line, sizeof(line), "%.1f,%lu,%lu,%lu,%.1f\n", s.minute, s.handles, s.gdi, s.user, s.privateMb);
            csv += line;
        }
        // Least-squares slope per hour, after warm-up.
        const auto slope = [&](auto value)
        {
            double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (const auto& s : samples)
            {
                if (s.minute < 10)
                    continue;
                const double x = s.minute / 60.0, y = value(s);
                n += 1, sx += x, sy += y, sxx += x * x, sxy += x * y;
            }
            return n < 3 ? 0.0 : (n * sxy - sx * sy) / (n * sxx - sx * sx);
        };
        char summary[256];
        snprintf(summary, sizeof(summary),
                 "# %llu rounds; per hour after warm-up: handles %+.1f, GDI %+.1f, USER %+.1f, private %+.2f MB\n",
                 static_cast<unsigned long long>(rounds), slope([](const Sample& s) { return double(s.handles); }),
                 slope([](const Sample& s) { return double(s.gdi); }),
                 slope([](const Sample& s) { return double(s.user); }),
                 slope([](const Sample& s) { return s.privateMb; }));
        csv += summary;
        std::error_code ignored;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ignored);
        std::ofstream(std::filesystem::path(path), std::ios::binary) << csv;
        ATP_LOG_INFO("Soak: {}", std::string(summary));
        Quit();
    }

    void App::ReloadSettings()
    {
        if (!m_engine || m_quitting)
        {
            return;
        }
        Engine::AppConfig config = Engine::LoadAppConfig();
        if (m_safeMode)
            Engine::ApplySafeMode(config);
        Common::Log::SetLevel(config.logLevel);
        m_autoUpdate = config.autoUpdate;
        if (config.activeProfile != m_activeProfile)
        {
            ATP_LOG_INFO("Profile: {}", config.activeProfile.empty() ? "none" : config.activeProfile);
            // A profile can bring its workspace when it becomes active.
            for (const auto& profile : config.profiles.profiles)
            {
                if (profile.name == config.activeProfile && !profile.workspace.empty())
                    m_engine->RestoreWorkspace(profile.workspace);
            }
        }
        m_activeProfile = config.activeProfile;
        m_chosenProfile = config.chosenProfile;
        m_profiles      = config.profiles;
        ScheduleProfileChecks();
        for (const auto& issue : config.issues)
        {
            ATP_LOG_WARN("settings.json {}: {}", issue.path, issue.message);
        }
        if (m_overlay)
        {
            get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>())
                ->SetReducedMotion(config.reducedMotion);
            get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>())
                ->SetMouseOptions(config.hoverSelect, config.hoverDelay);
            get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>())
                ->SetShowPerformance(config.showPerformance);
        }
        if (m_snapshots)
            m_snapshots->SetEnabled(config.lastFramePreviews);
        m_engine->SetMonitorLayouts(config.engine.monitorLayouts);
        m_engine->SetSizes(config.engine.textScale, config.engine.previewScale);
        m_engine->ReloadAppearance(config.engine.layoutName, config.engine.themeName, config.engine.darkMode,
                                   config.engine.portraitLayoutName);
        m_engine->ReloadKeymap(config.engine.keymapName);
        m_engine->SetBehaviour(config.engine);
        m_engine->ReloadRules();
        m_engine->SetMouseTriggers(config.engine.input.mouseTriggers);
        m_engine->SetDeviceInput(config.engine.devices);
        Engine::SetAppIdentity(config.appIdentity);
        m_engine->SetTabOptions(config.engine.switcher.tabMode, config.engine.switcher.recentTabs,
                                config.engine.switcher.springLoad, config.engine.tabSources);
        m_engine->SetListOptions(config.engine.switcher.search, config.engine.switcher.sort,
                                 config.engine.switcher.showClosed, config.engine.persistHistory);
        if (m_snapshots && m_snapshots->ReadsText() != config.engine.switcher.search.screenText)
        {
            SetScreenText(config.engine.switcher.search.screenText);
            if (m_snapshots->ReadsText())
                m_engine->RequestPictures(); // the windows open now, too
        }
        m_engine->SetPresets(config.engine.presets);
        m_engine->SetWorkspaces(config.engine.workspaces);
        m_workspaces = config.engine.workspaces;
        SetAutomation(config.automation);
    }

    // Reading the text in windows as their pictures are taken, on the Snapshots thread.
    void App::SetScreenText(bool on)
    {
        if (!m_snapshots)
            return;
        if (!on)
        {
            m_snapshots->SetTextReader(nullptr, nullptr);
            return;
        }
        // The app stops the snapshots before it lets go of the engine.
        m_snapshots->SetTextReader(Thumbnails::MakeOcrTextReader(),
                                   [engine = m_engine.get()](HWND window, std::wstring text)
                                   { engine->SetScreenText(window, std::move(text)); });
    }

    // The automation API: its pipe exists only while the setting is on.
    void App::SetAutomation(bool on)
    {
        if (!on)
        {
            m_automation.reset();
            return;
        }
        if (!m_engine || m_automation)
            return;
        auto automation = std::make_unique<Engine::EngineAutomation>(*m_engine);
        if (automation->Start())
            m_automation = std::move(automation);
    }

    void App::TogglePause()
    {
        if (!m_engine)
        {
            return;
        }
        const bool ok = m_engine->IsPaused() ? m_engine->Resume() : m_engine->Pause();
        if (!ok)
        {
            ATP_LOG_WARN("Pause/resume failed");
        }
        UpdateTooltip();
    }

    void App::UpdateTooltip()
    {
        if (m_tray && m_engine)
        {
            m_tray->SetTooltip(m_engine->IsPaused() ? Tr("tray.paused", L"AltTab+ (paused)")
                               : m_safeMode         ? Tr("tray.safeModeTip", L"AltTab+ (safe mode)")
                                                    : std::wstring(L"AltTab+"));
        }
    }

    void App::Quit()
    {
        Shutdown();
        Exit();
    }

    void App::Shutdown()
    {
        if (m_quitting)
        {
            return;
        }
        m_quitting = true;
        m_watcher.reset();
        if (m_foregroundHook)
        {
            UnhookWinEvent(m_foregroundHook);
            m_foregroundHook = nullptr;
        }
        if (m_profileTimer)
            m_profileTimer.Stop();
        if (m_updateTimer)
            m_updateTimer.Stop();
        m_automation.reset(); // before the engine: it waits for the engine's answers
        if (m_engine)
        {
            m_engine->RemoveObserver(m_observer);
            m_engine->Stop(); // unhooks: Windows' Alt+Tab works again from here
        }
        m_tray.reset();
        m_settings.reset();
        m_firstRun.reset();
        if (m_snapshots)
            m_snapshots->SetArrived(nullptr); // it calls the overlay
        if (m_overlay)
        {
            get_self<OverlayWindow>(m_overlay.as<AltTabPlus_UI::OverlayWindow>())->Shutdown();
            m_overlay.Close();
            m_overlay = nullptr;
        }
        m_engine.reset();
        m_snapshots.reset(); // after the engine and overlay: stops the capture thread
        if (m_started)
        {
            ATP_LOG_INFO("AltTabPlus stopped");
            Common::Crash::Uninstall();
            Common::Tracing::Unregister();
            Common::Log::Shutdown();
            m_started = false;
        }
    }
}
