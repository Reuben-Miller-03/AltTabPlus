// Console harness: a headless switcher. It runs the real engine (keyboard hook, window
// tracking, switching) and prints what the overlay would show. Alt+Tab really switches
// windows while it runs.

#include <Windows.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

#include "AltTabPlus.Common/CrashHandler.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/SingleInstance.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Tracing.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/EngineCore.h"

using namespace AltTabPlus::Common;
using namespace AltTabPlus::Engine;

namespace
{
    constexpr UINT kSnapshotMessage = WM_APP + 1;
    constexpr int kPauseHotkey      = 1;
    DWORD g_mainThreadId            = 0;

    // Ctrl+C / closing the console: stop the message loop so everything shuts down cleanly.
    BOOL WINAPI OnConsoleControl(DWORD)
    {
        PostThreadMessageW(g_mainThreadId, WM_QUIT, 0, 0);
        return TRUE;
    }

    std::string Describe(const SwitcherEntry& entry)
    {
        const auto& window = entry.window;
        std::string text   = ToUtf8(window.title) + "  -  " + ToUtf8(window.processName);
        if (entry.pinned)
            text += " [pinned]";
        if (window.state == AltTabPlus::WindowModel::WindowState::Minimized)
            text += " [minimised]";
        if (window.elevated)
            text += " [admin]";
        if (window.hung)
            text += " [not responding]";
        return text;
    }

    // Prints the differences between consecutive snapshots.
    class Printer
    {
    public:
        void Show(const SnapshotPtr& snapshot)
        {
            const StateSnapshot& now = *snapshot;
            const bool opened        = m_last.state == SwitcherState::Idle && now.state != SwitcherState::Idle;
            const bool closed        = m_last.state != SwitcherState::Idle && now.state == SwitcherState::Idle;

            if (opened)
            {
                std::cout << "\n[switcher open" << (now.sticky ? ", sticky" : "")
                          << (now.mode == SwitcherMode::CurrentApp ? ", current app only" : "") << "]\n";
                PrintList(now);
            }
            else if (now.state == SwitcherState::Visible && m_last.state == SwitcherState::Opening)
            {
                std::cout << "  (overlay would appear now)\n";
            }
            else if (now.state != SwitcherState::Idle && now.entries.size() != m_last.entries.size())
            {
                std::cout << "  list changed:\n";
                PrintList(now);
            }
            else if (now.state != SwitcherState::Idle && now.selected != m_last.selected && now.Selected())
            {
                std::cout << "  -> " << (now.selected + 1) << ". " << Describe(*now.Selected()) << "\n";
            }

            if (now.confirmTerminateProcessId && !m_last.confirmTerminateProcessId)
            {
                std::cout << "  End " << ToUtf8(now.confirmTerminateName)
                          << "? Enter = end it (unsaved work is lost), Escape = cancel\n";
            }
            if (now.showCheatSheet && !m_last.showCheatSheet && now.keymap)
            {
                PrintCheatSheet(now);
            }
            if (closed)
            {
                std::cout << "[switcher closed]\n";
            }
            std::cout.flush();
            m_last = now;
        }

    private:
        static void PrintList(const StateSnapshot& snapshot)
        {
            const std::size_t shown = std::min<std::size_t>(snapshot.entries.size(), 15);
            for (std::size_t i = 0; i < shown; ++i)
            {
                std::cout << (static_cast<int>(i) == snapshot.selected ? "  > " : "    ") << (i + 1) << ". "
                          << Describe(snapshot.entries[i]) << "\n";
            }
            if (snapshot.entries.size() > shown)
            {
                std::cout << "    ... and " << (snapshot.entries.size() - shown) << " more\n";
            }
        }

        static void PrintCheatSheet(const StateSnapshot& snapshot)
        {
            std::cout << "  Shortcuts while open:\n";
            for (const auto& binding : snapshot.keymap->WhileOpen())
            {
                std::cout << "    " << AltTabPlus::Input::FormatChord(binding.chord) << "\n";
            }
        }

        StateSnapshot m_last;
    };
}

int main()
{
    g_mainThreadId = GetCurrentThreadId();
    SetConsoleOutputCP(CP_UTF8); // window titles are printed as UTF-8

    Log::Config logConfig;
    logConfig.console = true;
    Log::Initialize(logConfig);
    Tracing::Register();
    Crash::Install();
    SetConsoleCtrlHandler(&OnConsoleControl, TRUE);
    ATP_LOG_INFO("TestBed starting. Log file: {}", ToUtf8(Log::CurrentFile().wstring()));

    // Only one AltTabPlus (app or TestBed) may hook Alt+Tab at a time.
    SingleInstance instance;
    if (!instance.Acquired())
    {
        ATP_LOG_ERROR("AltTabPlus is already running (the app or another TestBed). Quit it first.");
        return 1;
    }

    // %LOCALAPPDATA%\AltTabPlus\settings.json, plus your own themes/layouts/keymaps next to it.
    EngineCore engine;
    const AppConfig config      = LoadAppConfig();
    EngineCore::Options options = config.engine;
    Log::SetLevel(config.logLevel);
    SetAppIdentity(config.appIdentity);
    engine.AddObserver([](const SnapshotPtr&) { PostThreadMessageW(g_mainThreadId, kSnapshotMessage, 0, 0); });
    if (!engine.Start(options))
    {
        ATP_LOG_ERROR("Could not start the engine.");
        return 1;
    }

    // A regular Windows hotkey, so it still works while the hook is paused (unhooked).
    const bool pauseHotkey =
        RegisterHotKey(nullptr, kPauseHotkey, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, 'P') != FALSE;

    std::cout << "\nLayout \"" << options.layoutName << "\", theme \"" << options.themeName << "\", keymap \""
              << (options.keymapName.empty() ? "windows" : options.keymapName) << "\"";
    if (!engine.CustomizationIssues().empty())
    {
        std::cout << " (" << engine.CustomizationIssues().size() << " problems; see the log)";
    }
    std::cout << "\nHeadless switcher running: Alt+Tab really switches windows.\n"
                 "Hold Alt and use Tab / Shift+Tab / arrows / 1-9; release Alt to switch, Escape to cancel.\n"
                 "While open: Ctrl+W close, Ctrl+M minimise, Ctrl+X maximise, Ctrl+P pin, Shift+arrows move\n"
                 "monitor, Ctrl+Shift+Delete end process, ? shortcuts. Ctrl+Alt+Tab opens sticky mode.\n"
              << (pauseHotkey ? "Ctrl+Alt+Shift+P pauses/resumes (paused = Windows' own Alt+Tab).\n" : "")
              << "Ctrl+C quits.\n"
              << std::endl;

    Printer printer;
    std::uint64_t printedVersion = 0;
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (msg.message == kSnapshotMessage)
        {
            // Several notifications may arrive at once; print each new snapshot once.
            const SnapshotPtr latest = engine.Latest();
            if (latest->version != printedVersion)
            {
                printedVersion = latest->version;
                printer.Show(latest);
            }
            continue;
        }
        if (msg.message == WM_HOTKEY && msg.wParam == kPauseHotkey)
        {
            const bool ok = engine.IsPaused() ? engine.Resume() : engine.Pause();
            std::cout << (engine.IsPaused() ? "[paused: Windows handles Alt+Tab]\n" : "[resumed]\n")
                      << (ok ? "" : "[pause/resume failed]\n") << std::flush;
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (pauseHotkey)
    {
        UnregisterHotKey(nullptr, kPauseHotkey);
    }
    engine.Stop();
    ATP_LOG_INFO("TestBed stopped; keyboard hook removed.");
    Crash::Uninstall();
    Tracing::Unregister();
    Log::Shutdown();
    return 0;
}
