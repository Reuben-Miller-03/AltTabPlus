#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "AppConfig.h"

namespace AltTabPlus::Engine
{
    // Safe mode: if AltTabPlus keeps crashing, it starts with the
    // built-in theme, layout and keymap and without previews, per-app rules, profiles or mouse
    // triggers, so a bad file or setting can't stop it working. The user leaves it from the tray
    // ("Restart normally").
    inline constexpr int kCrashLoopCount = 3;
    inline constexpr std::chrono::minutes kCrashLoopWindow{10};

    struct SafeModeDecision
    {
        bool on = false;
        std::string reason; // for the log and the tray tooltip
    };

    // On when asked for (--safe-mode), or when kCrashLoopCount crashes happened within
    // kCrashLoopWindow before `now` — unless the user asked to start normally (--normal-mode).
    SafeModeDecision DecideSafeMode(const std::vector<std::chrono::system_clock::time_point>& crashes,
                                    std::chrono::system_clock::time_point now, bool requested, bool normalRequested);

    // When the crash dumps in `folder` (Common::Crash) were written.
    std::vector<std::chrono::system_clock::time_point> CrashTimes(const std::filesystem::path& folder);

    // Turns a loaded configuration into the safe one.
    void ApplySafeMode(AppConfig& config);
}
