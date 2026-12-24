#pragma once

#include <Windows.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace AltTabPlus::Tests
{
    // A fresh folder under %TEMP% that is deleted when the object goes out of scope.
    class TempDirectory
    {
    public:
        TempDirectory()
        {
            static std::atomic<int> counter{0};
            m_path = std::filesystem::temp_directory_path() /
                     ("AltTabPlusTests-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(++counter));
            std::filesystem::remove_all(m_path);
            std::filesystem::create_directories(m_path);
        }

        ~TempDirectory()
        {
            std::error_code ec;
            std::filesystem::remove_all(m_path, ec);
        }

        TempDirectory(const TempDirectory&)            = delete;
        TempDirectory& operator=(const TempDirectory&) = delete;

        const std::filesystem::path& Path() const noexcept { return m_path; }

    private:
        std::filesystem::path m_path;
    };

    inline std::string ReadFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        std::ostringstream contents;
        contents << stream.rdbuf();
        return contents.str();
    }
}
