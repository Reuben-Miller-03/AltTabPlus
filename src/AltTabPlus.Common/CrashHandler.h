#pragma once

#include <Windows.h>

#include <cstddef>
#include <filesystem>

namespace AltTabPlus::Common::Crash
{
    // Crash handling. On an unhandled exception, std::terminate,
    // abort(), a pure virtual call or an invalid CRT parameter, the handler:
    //   1. runs every emergency cleanup (e.g. unhook the keyboard so Alt+Tab works again),
    //   2. writes a minidump to the dump folder,
    //   3. logs a critical message and ends the process.
    // Code on the crash path avoids the heap and locks, since either may be broken.

    struct Config
    {
        // Folder for .dmp files. Empty = DefaultDirectory().
        std::filesystem::path directory;
        // Older dumps beyond this many are deleted when Install() runs.
        std::size_t maxDumps = 10;
    };

    // %LOCALAPPDATA%\AltTabPlus\crashes
    std::filesystem::path DefaultDirectory();

    // Installs the handlers process-wide. Call once, early in startup.
    void Install(const Config& config = {});

    // Restores the previous unhandled-exception filter and CRT handlers.
    void Uninstall();

    using CleanupFunction = void (*)(void* context) noexcept;

    // Registers a cleanup to run first when the process crashes. It must be safe to run in a
    // broken process: no allocation, no locks, no logging. Up to 16 at once.
    // Returns an id for RemoveEmergencyCleanup, or -1 if all slots are taken.
    int AddEmergencyCleanup(CleanupFunction function, void* context) noexcept;
    void RemoveEmergencyCleanup(int id) noexcept;

    // Runs every registered cleanup now (also used on the crash path).
    void RunEmergencyCleanup() noexcept;

    // Writes a minidump of the current process to the dump folder and returns its path
    // (empty on failure). `exception` may be null for a dump without exception context.
    std::filesystem::path WriteDump(EXCEPTION_POINTERS* exception = nullptr) noexcept;
}
