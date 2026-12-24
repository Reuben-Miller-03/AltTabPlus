#include "FileWatcher.h"

#include <algorithm>
#include <array>
#include <set>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::Settings
{
    bool FileWatcher::Start(const std::filesystem::path& folder, Callback callback, std::chrono::milliseconds debounce)
    {
        Stop();
        m_folder   = folder;
        m_callback = std::move(callback);
        m_debounce = debounce;
        m_directory =
            CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (m_directory == INVALID_HANDLE_VALUE)
        {
            ATP_LOG_WARN("Can't watch {} for changes (error {})", Common::ToUtf8(folder.wstring()), GetLastError());
            return false;
        }
        m_stop   = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_thread = std::thread(&FileWatcher::Run, this);
        return true;
    }

    void FileWatcher::Stop()
    {
        if (m_thread.joinable())
        {
            SetEvent(m_stop);
            m_thread.join();
        }
        if (m_directory != INVALID_HANDLE_VALUE)
        {
            CloseHandle(m_directory);
            m_directory = INVALID_HANDLE_VALUE;
        }
        if (m_stop)
        {
            CloseHandle(m_stop);
            m_stop = nullptr;
        }
    }

    void FileWatcher::Run()
    {
        SetThreadDescription(GetCurrentThread(), L"FileWatcher");
        alignas(DWORD) std::array<std::byte, 64 * 1024> buffer{};
        OVERLAPPED overlapped{};
        overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

        std::set<std::filesystem::path> pending;
        bool listening          = false;
        constexpr DWORD kFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                  FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE;

        for (;;)
        {
            if (!listening)
            {
                ResetEvent(overlapped.hEvent);
                if (!ReadDirectoryChangesW(m_directory, buffer.data(), static_cast<DWORD>(buffer.size()), TRUE, kFilter,
                                           nullptr, &overlapped, nullptr))
                {
                    ATP_LOG_WARN("Stopped watching {} (error {})", Common::ToUtf8(m_folder.wstring()), GetLastError());
                    break;
                }
                listening = true;
            }

            const DWORD timeout     = pending.empty() ? INFINITE : static_cast<DWORD>(m_debounce.count());
            const HANDLE handles[2] = {m_stop, overlapped.hEvent};
            const DWORD waited      = WaitForMultipleObjects(2, handles, FALSE, timeout);

            if (waited == WAIT_OBJECT_0) // stop
            {
                break;
            }
            if (waited == WAIT_TIMEOUT) // quiet for the debounce time: report
            {
                std::vector<std::filesystem::path> changed(pending.begin(), pending.end());
                pending.clear();
                if (m_callback)
                {
                    m_callback(changed);
                }
                continue;
            }

            DWORD bytes = 0;
            GetOverlappedResult(m_directory, &overlapped, &bytes, FALSE);
            listening = false;
            if (bytes == 0)
            {
                pending.insert(m_folder); // overflow: changes were lost, reload everything
                continue;
            }
            for (auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data());;)
            {
                const std::wstring name(info->FileName, info->FileNameLength / sizeof(wchar_t));
                const std::filesystem::path path = m_folder / name;
                if (path.extension() != L".tmp")
                {
                    pending.insert(path);
                }
                if (info->NextEntryOffset == 0)
                {
                    break;
                }
                info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(reinterpret_cast<const std::byte*>(info) +
                                                                        info->NextEntryOffset);
            }
        }

        if (listening)
        {
            CancelIoEx(m_directory, &overlapped);
            DWORD ignored = 0;
            GetOverlappedResult(m_directory, &overlapped, &ignored, TRUE);
        }
        CloseHandle(overlapped.hEvent);
    }
}
