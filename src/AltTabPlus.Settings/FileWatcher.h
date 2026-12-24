#pragma once

#include <Windows.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <thread>
#include <vector>

namespace AltTabPlus::Settings
{
    // Watches a folder (and its subfolders) for file changes on a background thread
    // (ReadDirectoryChangesW). Changes are collected until things are quiet for the debounce
    // time, then reported once, so an editor saving a file in several steps produces one
    // notification. Our own "*.tmp" files (atomic saves) are never reported. If Windows drops
    // events (buffer overflow), the folder itself is reported: reload everything.
    class FileWatcher
    {
    public:
        // Called on the watcher's thread with the changed files (absolute paths, no duplicates).
        using Callback = std::function<void(const std::vector<std::filesystem::path>& changed)>;

        FileWatcher() = default;
        ~FileWatcher() { Stop(); }

        FileWatcher(const FileWatcher&)            = delete;
        FileWatcher& operator=(const FileWatcher&) = delete;

        bool Start(const std::filesystem::path& folder, Callback callback,
                   std::chrono::milliseconds debounce = std::chrono::milliseconds(200));
        void Stop();
        bool IsRunning() const noexcept { return m_thread.joinable(); }

    private:
        void Run();

        std::filesystem::path m_folder;
        Callback m_callback;
        std::chrono::milliseconds m_debounce{200};
        HANDLE m_directory = INVALID_HANDLE_VALUE;
        HANDLE m_stop      = nullptr;
        std::thread m_thread;
    };
}
