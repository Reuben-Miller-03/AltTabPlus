#include "InputSystem.h"

#include <Windows.h>
#include <shellapi.h>

#include <future>
#include <memory>

#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Common/CrashHandler.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Timing.h"
#include "AltTabPlus.Common/Tracing.h"

#pragma comment(lib, "shell32.lib")

namespace AltTabPlus::Input
{
    using namespace std::chrono_literals;

    InputSystem::~InputSystem()
    {
        Stop();
    }

    bool InputSystem::Start(Options options, std::vector<ResolvedBinding> globalBindings,
                            std::function<void()> onEvents)
    {
        InputSystem* expected = nullptr;
        if (!s_active.compare_exchange_strong(expected, this))
        {
            ATP_LOG_ERROR("Input: another InputSystem is already running");
            return false;
        }

        m_options  = std::move(options);
        m_excluded = m_options.excludedProcesses;
        m_queue    = std::make_unique<Common::SpscQueue<InputEvent>>(m_options.queueCapacity);
        m_onEvents = std::move(onEvents);
        m_filter.SetBindings(std::move(globalBindings));
        m_filter.SetFastSearch(m_options.fastSearchKey, m_options.fastSearchCommand);
        m_mouse.SetTriggers(m_options.mouseTriggers);
        m_mouse.SetMonitors(m_options.monitors);
        m_mouseCommand = m_options.mouseCommand;
        m_filter.SetPassThroughCheck([this] { return ShouldPassThrough(); });
        m_filter.SetAcceptInjected(m_options.acceptInjectedInput);
        m_open.store(false);
        m_paused.store(false);

        // If the process crashes, release the keyboard before anything else.
        m_cleanupId = Common::Crash::AddEmergencyCleanup(&InputSystem::EmergencyUnhook, this);

        Common::MessageThread::Callbacks callbacks;
        callbacks.onStart = [this]
        {
            if (!InstallHook())
            {
                return false;
            }
            UpdateMouseHook();
            m_timer = SetTimer(nullptr, 0, static_cast<UINT>(m_options.watchdogInterval.count()),
                               &InputSystem::WatchdogTimerProc);
            return true;
        };
        callbacks.onStop = [this]
        {
            if (m_timer)
            {
                KillTimer(nullptr, m_timer);
                m_timer = 0;
            }
            RemoveHook();
            if (HHOOK mouse = m_mouseHook.exchange(nullptr))
            {
                UnhookWindowsHookEx(mouse);
            }
        };

        if (!m_thread.Start(std::move(callbacks)))
        {
            Common::Crash::RemoveEmergencyCleanup(m_cleanupId);
            m_cleanupId = -1;
            s_active.store(nullptr);
            return false;
        }
        ATP_LOG_INFO("Input: keyboard hook running");
        return true;
    }

    void InputSystem::Stop()
    {
        if (s_active.load() != this)
        {
            return;
        }
        m_thread.Stop(); // onStop removes the hook on the input thread
        Common::Crash::RemoveEmergencyCleanup(m_cleanupId);
        m_cleanupId = -1;
        m_open.store(false);
        s_active.store(nullptr);
        ATP_LOG_INFO("Input: stopped ({} dropped events, {} hook reinstalls, {} slow hook calls)", m_dropped.load(),
                     m_reinstalls.load(), m_slowCalls.load());
    }

    std::optional<InputEvent> InputSystem::PopEvent()
    {
        return m_queue ? m_queue->TryPop() : std::nullopt;
    }

    bool InputSystem::RunOnInputThread(std::function<bool()> work)
    {
        if (!m_thread.IsRunning())
        {
            return false;
        }
        if (m_thread.IsCurrentThread())
        {
            return work();
        }
        auto promise = std::make_shared<std::promise<bool>>();
        auto future  = promise->get_future();
        if (!m_thread.Post([promise, work = std::move(work)] { promise->set_value(work()); }))
        {
            return false;
        }
        if (future.wait_for(5s) != std::future_status::ready)
        {
            ATP_LOG_ERROR("Input: input thread didn't respond");
            return false;
        }
        return future.get();
    }

    void InputSystem::SetBindings(std::vector<ResolvedBinding> globalBindings)
    {
        m_thread.Post([this, bindings = std::move(globalBindings)]() mutable
                      { m_filter.SetBindings(std::move(bindings)); });
    }

    void InputSystem::SetFastSearch(std::uint8_t key, CommandIndex command)
    {
        m_thread.Post([this, key, command] { m_filter.SetFastSearch(key, command); });
    }

    void InputSystem::SetExcludedProcesses(std::vector<std::wstring> processes)
    {
        m_thread.Post(
            [this, processes = std::move(processes)]() mutable
            {
                m_excluded     = std::move(processes);
                m_cachedWindow = nullptr;
            });
    }

    void InputSystem::SetPassThroughFullscreen(bool on)
    {
        m_thread.Post([this, on] { m_options.passThroughFullscreen = on; });
    }

    bool InputSystem::Pause()
    {
        return RunOnInputThread(
            [this]
            {
                RemoveHook();
                if (HHOOK mouse = m_mouseHook.exchange(nullptr))
                {
                    UnhookWindowsHookEx(mouse);
                }
                m_paused.store(true);
                m_open.store(false);
                ATP_LOG_INFO("Input: paused; Windows handles Alt+Tab");
                return true;
            });
    }

    bool InputSystem::Resume()
    {
        return RunOnInputThread(
            [this]
            {
                m_filter.Reset(); // keys may have changed while we weren't watching
                const bool ok = InstallHook();
                m_paused.store(!ok);
                UpdateMouseHook();
                ATP_LOG_INFO("Input: {}", ok ? "resumed" : "could not resume");
                return ok;
            });
    }

    bool InputSystem::InstallHook()
    {
        if (m_hook.load())
        {
            return true;
        }
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, &InputSystem::HookProc, GetModuleHandleW(nullptr), 0);
        if (!hook)
        {
            ATP_LOG_ERROR("Input: SetWindowsHookEx failed (error {})", GetLastError());
            return false;
        }
        m_hook.store(hook);
        return true;
    }

    void InputSystem::RemoveHook()
    {
        if (HHOOK hook = m_hook.exchange(nullptr))
        {
            UnhookWindowsHookEx(hook);
        }
    }

    void InputSystem::EmergencyUnhook(void* self) noexcept
    {
        if (HHOOK hook = static_cast<InputSystem*>(self)->m_hook.exchange(nullptr))
        {
            UnhookWindowsHookEx(hook);
        }
        if (HHOOK mouse = static_cast<InputSystem*>(self)->m_mouseHook.exchange(nullptr))
        {
            UnhookWindowsHookEx(mouse);
        }
    }

    void InputSystem::SetMouseTriggers(MouseTriggers triggers, CommandIndex command)
    {
        m_thread.Post(
            [this, triggers, command]
            {
                m_mouse.SetTriggers(triggers);
                m_mouseCommand = command;
                UpdateMouseHook();
            });
    }

    void InputSystem::SetMonitors(std::vector<ScreenRect> monitors)
    {
        m_thread.Post([this, monitors = std::move(monitors)]() mutable { m_mouse.SetMonitors(std::move(monitors)); });
    }

    void InputSystem::Recover(bool reinstallHooks)
    {
        m_thread.Post(
            [this, reinstallHooks]
            {
                m_filter.Reset();
                m_open.store(false);
                if (!reinstallHooks || m_paused.load())
                {
                    return;
                }
                RemoveHook();
                if (InstallHook())
                {
                    m_reinstalls.fetch_add(1);
                }
                if (HHOOK mouse = m_mouseHook.exchange(nullptr))
                {
                    UnhookWindowsHookEx(mouse);
                }
                UpdateMouseHook();
                ATP_LOG_INFO("Input: hooks reinstalled after a session change");
            });
    }

    void InputSystem::UpdateMouseHook()
    {
        const bool wanted = m_mouse.Triggers().Any() && m_mouseCommand != kNoCommand && !m_paused.load();
        if (wanted && !m_mouseHook.load())
        {
            HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, &InputSystem::MouseProc, GetModuleHandleW(nullptr), 0);
            if (!hook)
            {
                ATP_LOG_ERROR("Input: mouse hook failed (error {})", GetLastError());
                return;
            }
            m_mouseHook.store(hook);
            ATP_LOG_INFO("Input: mouse triggers on");
        }
        else if (!wanted)
        {
            if (HHOOK hook = m_mouseHook.exchange(nullptr))
            {
                UnhookWindowsHookEx(hook);
                ATP_LOG_INFO("Input: mouse triggers off");
            }
        }
    }

    void InputSystem::QueueEvent(const InputEvent& event)
    {
        if (m_queue->TryPush(event))
        {
            if (m_onEvents)
            {
                m_onEvents();
            }
        }
        else
        {
            m_dropped.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // Like HookProc: classify, decide with the pure filter, post. Nothing slow here.
    LRESULT CALLBACK InputSystem::MouseProc(int code, WPARAM wParam, LPARAM lParam)
    {
        InputSystem* self = s_active.load(std::memory_order_acquire);
        if (code != HC_ACTION || !self)
        {
            return CallNextHookEx(nullptr, code, wParam, lParam);
        }
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        MouseHookEvent event;
        event.x        = info->pt.x;
        event.y        = info->pt.y;
        event.injected = (info->flags & LLMHF_INJECTED) != 0;
        switch (wParam)
        {
        case WM_MOUSEMOVE: event.kind = MouseHookEvent::Kind::Move; break;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            event.kind = wParam == WM_XBUTTONDOWN ? MouseHookEvent::Kind::ButtonDown : MouseHookEvent::Kind::ButtonUp;
            event.button =
                HIWORD(info->mouseData) == XBUTTON1 ? MouseTriggers::Button::Back : MouseTriggers::Button::Forward;
            break;
        default: event.kind = MouseHookEvent::Kind::Other; break;
        }
        if (event.kind == MouseHookEvent::Kind::Other)
        {
            return CallNextHookEx(nullptr, code, wParam, lParam);
        }
        const MouseDecision decision = self->m_mouse.Process(event);
        const bool open              = self->m_open.load(std::memory_order_acquire);
        // A corner or edge does nothing while the switcher is up; the button steps through it.
        if (decision.fire && (!open || event.kind != MouseHookEvent::Kind::Move))
        {
            self->m_filter.OpenFromMouse();
            InputEvent post;
            post.type    = InputEventType::Command;
            post.command = self->m_mouseCommand;
            post.time    = info->time;
            self->QueueEvent(post);
        }
        return decision.swallow ? 1 : CallNextHookEx(nullptr, code, wParam, lParam);
    }

    bool InputSystem::SendKeyTap(std::uint8_t vk, std::uintptr_t signature) noexcept
    {
        INPUT inputs[2]{};
        for (INPUT& input : inputs)
        {
            input.type           = INPUT_KEYBOARD;
            input.ki.wVk         = vk;
            input.ki.dwExtraInfo = signature;
        }
        inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
        return SendInput(2, inputs, sizeof(INPUT)) == 2;
    }

    LRESULT CALLBACK InputSystem::HookProc(int code, WPARAM wParam, LPARAM lParam)
    {
        InputSystem* self = s_active.load(std::memory_order_acquire);
        if (code != HC_ACTION || !self)
        {
            return CallNextHookEx(nullptr, code, wParam, lParam);
        }

        const Common::Stopwatch stopwatch;
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        HookKeyEvent event;
        event.vk        = static_cast<std::uint8_t>(info->vkCode);
        event.scanCode  = static_cast<std::uint16_t>(info->scanCode);
        event.extended  = (info->flags & LLKHF_EXTENDED) != 0;
        event.down      = (info->flags & LLKHF_UP) == 0;
        event.injected  = (info->flags & LLKHF_INJECTED) != 0;
        event.extraInfo = info->dwExtraInfo;
        event.time      = info->time;

        const HookDecision decision = self->m_filter.Process(event);
        if (decision.probeSeen)
        {
            self->m_watchdog.OnProbeSeen();
        }
        else
        {
            ++self->m_hookEvents;
        }
        if (decision.injectMask)
        {
            SendKeyTap(kMaskKey, kMaskSignature);
        }
        if (decision.replayKey != 0)
        {
            SendKeyTap(decision.replayKey, kReplaySignature);
        }
        if (decision.post.type != InputEventType::None)
        {
            if (self->m_queue->TryPush(decision.post))
            {
                if (self->m_onEvents)
                {
                    self->m_onEvents();
                }
            }
            else
            {
                self->m_dropped.fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (stopwatch.Elapsed() > 1ms)
        {
            self->m_slowCalls.fetch_add(1, std::memory_order_relaxed);
        }
        if (decision.swallow)
        {
            return 1;
        }
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    void CALLBACK InputSystem::WatchdogTimerProc(HWND, UINT, UINT_PTR, DWORD)
    {
        if (InputSystem* self = s_active.load())
        {
            self->OnWatchdogTick();
        }
    }

    void InputSystem::OnWatchdogTick()
    {
        if (m_paused.load() || !m_hook.load())
        {
            return;
        }
        LASTINPUTINFO lastInput{sizeof(LASTINPUTINFO), 0};
        GetLastInputInfo(&lastInput);
        switch (m_watchdog.OnTick({lastInput.dwTime, m_hookEvents}))
        {
        case HookWatchdog::Action::None: break;
        case HookWatchdog::Action::SendProbe:
            if (!SendKeyTap(kMaskKey, kProbeSignature))
            {
                // Input is blocked (e.g. the PC is locked); we can't test the hook, so don't
                // treat the missing probe as a dead hook.
                m_watchdog.OnProbeSeen();
            }
            break;
        case HookWatchdog::Action::Reinstall:
            ATP_LOG_WARN("Input: keyboard hook stopped receiving keys; reinstalling it");
            RemoveHook();
            m_filter.Reset();
            if (InstallHook())
            {
                m_reinstalls.fetch_add(1);
            }
            break;
        }
    }

    bool InputSystem::ShouldPassThrough()
    {
        if (m_options.passThroughFullscreen)
        {
            QUERY_USER_NOTIFICATION_STATE state{};
            if (SUCCEEDED(SHQueryUserNotificationState(&state)) && state == QUNS_RUNNING_D3D_FULL_SCREEN)
            {
                return true;
            }
        }
        if (m_excluded.empty())
        {
            return false;
        }
        HWND foreground = GetForegroundWindow();
        if (!foreground)
        {
            return false;
        }
        if (foreground == m_cachedWindow)
        {
            return m_cachedExcluded;
        }

        bool excluded = false;
        DWORD pid     = 0;
        GetWindowThreadProcessId(foreground, &pid);
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))
        {
            wchar_t path[MAX_PATH * 2];
            DWORD size = static_cast<DWORD>(std::size(path));
            if (QueryFullProcessImageNameW(process, 0, path, &size))
            {
                const wchar_t* name = wcsrchr(path, L'\\');
                name                = name ? name + 1 : path;
                for (const auto& candidate : m_excluded)
                {
                    if (CompareStringOrdinal(name, -1, candidate.c_str(), -1, TRUE) == CSTR_EQUAL)
                    {
                        excluded = true;
                        break;
                    }
                }
            }
            CloseHandle(process);
        }
        m_cachedWindow   = foreground;
        m_cachedExcluded = excluded;
        return excluded;
    }
}
