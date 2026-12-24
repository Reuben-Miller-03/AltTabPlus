#pragma once

#include <Windows.h>

#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>

namespace AltTabPlus::Common
{
    // A worker thread running a Win32 message loop. Low-level hooks (WH_KEYBOARD_LL) and
    // out-of-context WinEvent hooks only fire on a thread that pumps messages, so the input
    // and engine threads (docs/architecture.md) are MessageThreads.
    //
    // Work reaches the thread in two ways:
    //  - Post(task): runs a std::function on the thread, in order. Convenient, but allocates.
    //  - Wake(): runs the wake handler given to Start(). Use after pushing to a lock-free
    //    queue on hot paths; repeated Wake() calls before the handler runs are merged.
    //
    // Messages go to a hidden message-only window rather than PostThreadMessage, so they
    // aren't lost while a modal loop (e.g. a MessageBox) runs on the thread.
    class MessageThread
    {
    public:
        explicit MessageThread(std::string name);
        ~MessageThread();

        MessageThread(const MessageThread&)            = delete;
        MessageThread& operator=(const MessageThread&) = delete;

        struct Callbacks
        {
            // Runs on the new thread before the loop starts (e.g. install hooks).
            // Returning false aborts startup and Start() returns false.
            std::function<bool()> onStart;
            // Runs on the thread after the loop ends (e.g. remove hooks).
            std::function<void()> onStop;
            // Runs on the thread after Wake().
            std::function<void()> onWake;
        };

        // Starts the thread and waits until its loop is ready (or onStart failed).
        bool Start(Callbacks callbacks = {});

        // Runs tasks posted before this call, stops the loop and joins the thread.
        // Safe to call more than once. Must not be called from the thread itself.
        void Stop();

        // Queues a task. Returns false if the thread isn't running.
        bool Post(std::function<void()> task);

        // Asks the thread to run onWake. Cheap, never blocks, safe from any thread
        // (including low-level hook callbacks). Returns false if the thread isn't running.
        bool Wake() noexcept;

        bool IsRunning() const noexcept { return m_running.load(std::memory_order_acquire); }
        bool IsCurrentThread() const noexcept { return GetCurrentThreadId() == m_threadId.load(); }
        DWORD ThreadId() const noexcept { return m_threadId.load(); }
        const std::string& Name() const noexcept { return m_name; }

    private:
        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
        void ThreadMain(Callbacks callbacks, std::promise<bool>* started);
        void RunTasks();
        void RunTask(const std::function<void()>& task) noexcept;

        std::string m_name;
        std::thread m_thread;
        std::atomic<HWND> m_window{nullptr};
        std::atomic<DWORD> m_threadId{0};
        std::atomic<bool> m_running{false};
        std::atomic<bool> m_wakePending{false};
        std::function<void()> m_onWake;

        std::mutex m_tasksMutex; // guards m_tasks, m_tasksPending and Post/Stop's view of m_running
        std::deque<std::function<void()>> m_tasks;
        bool m_tasksPending = false; // a "run tasks" message is already queued
    };
}
