#include "MessageThread.h"

#include <exception>
#include <mutex>

#include "Assert.h"
#include "Log.h"
#include "StringConvert.h"

namespace AltTabPlus::Common
{
    namespace
    {
        constexpr UINT kRunTasksMessage = WM_APP + 1;
        constexpr UINT kWakeMessage     = WM_APP + 2;
        constexpr UINT kQuitMessage     = WM_APP + 3;

        constexpr const wchar_t* kWindowClass = L"AltTabPlus.MessageThread";

        bool RegisterWindowClass(WNDPROC proc)
        {
            static std::once_flag once;
            static bool registered = false;
            std::call_once(once,
                           [&]
                           {
                               WNDCLASSEXW windowClass{};
                               windowClass.cbSize        = sizeof(windowClass);
                               windowClass.lpfnWndProc   = proc;
                               windowClass.hInstance     = GetModuleHandleW(nullptr);
                               windowClass.lpszClassName = kWindowClass;
                               registered =
                                   RegisterClassExW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
                           });
            return registered;
        }
    }

    MessageThread::MessageThread(std::string name) : m_name(std::move(name)) {}

    MessageThread::~MessageThread()
    {
        Stop();
    }

    bool MessageThread::Start(Callbacks callbacks)
    {
        ATP_ASSERT_MSG(!m_thread.joinable(), "MessageThread '{}' started twice", m_name);
        if (m_thread.joinable())
        {
            return IsRunning();
        }
        if (!RegisterWindowClass(&MessageThread::WindowProc))
        {
            ATP_LOG_ERROR("MessageThread '{}': could not register window class (error {})", m_name, GetLastError());
            return false;
        }

        std::promise<bool> started;
        std::future<bool> result = started.get_future();
        m_thread                 = std::thread(&MessageThread::ThreadMain, this, std::move(callbacks), &started);
        const bool ok            = result.get();
        if (!ok)
        {
            m_thread.join();
        }
        return ok;
    }

    void MessageThread::Stop()
    {
        if (!m_thread.joinable())
        {
            return;
        }
        ATP_ASSERT_MSG(!IsCurrentThread(), "MessageThread '{}' can't stop itself", m_name);
        if (IsCurrentThread())
        {
            return;
        }
        {
            std::lock_guard lock(m_tasksMutex);
            m_running.store(false, std::memory_order_release);
        }
        // The quit message is queued behind any pending task messages, so earlier Posts still run.
        if (HWND window = m_window.load())
        {
            PostMessageW(window, kQuitMessage, 0, 0);
        }
        m_thread.join();
    }

    bool MessageThread::Post(std::function<void()> task)
    {
        HWND window = nullptr;
        {
            std::lock_guard lock(m_tasksMutex);
            if (!m_running.load(std::memory_order_acquire))
            {
                return false;
            }
            m_tasks.push_back(std::move(task));
            if (m_tasksPending)
            {
                return true; // the queued message will pick this task up too
            }
            m_tasksPending = true;
            window         = m_window.load();
        }
        if (!PostMessageW(window, kRunTasksMessage, 0, 0))
        {
            std::lock_guard lock(m_tasksMutex);
            m_tasksPending = false;
            if (!m_running.load(std::memory_order_acquire))
            {
                return true; // raced with Stop(), which runs every queued task before exiting
            }
            ATP_LOG_ERROR("MessageThread '{}': PostMessage failed (error {})", m_name, GetLastError());
            return false;
        }
        return true;
    }

    bool MessageThread::Wake() noexcept
    {
        if (!m_running.load(std::memory_order_acquire))
        {
            return false;
        }
        if (m_wakePending.exchange(true, std::memory_order_acq_rel))
        {
            return true; // already queued
        }
        if (!PostMessageW(m_window.load(), kWakeMessage, 0, 0))
        {
            m_wakePending.store(false, std::memory_order_release);
            return false;
        }
        return true;
    }

    void MessageThread::RunTask(const std::function<void()>& task) noexcept
    {
        try
        {
            task();
        }
        catch (const std::exception& e)
        {
            ATP_LOG_ERROR("MessageThread '{}': task threw: {}", m_name, e.what());
        }
        catch (...)
        {
            ATP_LOG_ERROR("MessageThread '{}': task threw an unknown exception", m_name);
        }
    }

    void MessageThread::RunTasks()
    {
        std::deque<std::function<void()>> tasks;
        {
            std::lock_guard lock(m_tasksMutex);
            tasks.swap(m_tasks);
            m_tasksPending = false;
        }
        for (const auto& task : tasks)
        {
            RunTask(task);
        }
    }

    LRESULT CALLBACK MessageThread::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* self = reinterpret_cast<MessageThread*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self)
        {
            switch (message)
            {
            case kRunTasksMessage: self->RunTasks(); return 0;
            case kWakeMessage:
                // Clear first so a Wake() during the handler queues another run.
                self->m_wakePending.store(false, std::memory_order_release);
                if (self->m_onWake)
                {
                    self->RunTask(self->m_onWake);
                }
                return 0;
            case kQuitMessage:
                self->RunTasks();
                PostQuitMessage(0);
                return 0;
            default: break;
            }
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    void MessageThread::ThreadMain(Callbacks callbacks, std::promise<bool>* started)
    {
        SetThreadDescription(GetCurrentThread(), ToUtf16(m_name).c_str());
        m_threadId.store(GetCurrentThreadId());
        m_onWake = std::move(callbacks.onWake);

        HWND window = CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                      GetModuleHandleW(nullptr), this);
        if (!window)
        {
            ATP_LOG_ERROR("MessageThread '{}': could not create message window (error {})", m_name, GetLastError());
            m_threadId.store(0);
            started->set_value(false);
            return;
        }
        m_window.store(window);

        bool startOk = true;
        if (callbacks.onStart)
        {
            try
            {
                startOk = callbacks.onStart();
            }
            catch (const std::exception& e)
            {
                ATP_LOG_ERROR("MessageThread '{}': onStart threw: {}", m_name, e.what());
                startOk = false;
            }
            catch (...)
            {
                startOk = false;
            }
        }
        if (!startOk)
        {
            m_window.store(nullptr);
            DestroyWindow(window);
            m_threadId.store(0);
            started->set_value(false);
            return;
        }

        m_running.store(true, std::memory_order_release);
        started->set_value(true); // `started` is invalid after this line
        ATP_LOG_DEBUG("MessageThread '{}' started", m_name);

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (callbacks.onStop)
        {
            RunTask(callbacks.onStop);
        }
        m_window.store(nullptr);
        DestroyWindow(window);
        m_threadId.store(0);
        ATP_LOG_DEBUG("MessageThread '{}' stopped", m_name);
    }
}
