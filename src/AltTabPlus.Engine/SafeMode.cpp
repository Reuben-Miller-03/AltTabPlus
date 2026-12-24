#include "SafeMode.h"

#include <format>

namespace AltTabPlus::Engine
{
    SafeModeDecision DecideSafeMode(const std::vector<std::chrono::system_clock::time_point>& crashes,
                                    std::chrono::system_clock::time_point now, bool requested, bool normalRequested)
    {
        if (requested)
            return {true, "started with --safe-mode"};
        if (normalRequested)
            return {};
        int recent = 0;
        for (const auto crash : crashes)
        {
            if (crash <= now && now - crash <= kCrashLoopWindow)
                ++recent;
        }
        if (recent >= kCrashLoopCount)
            return {true, std::format("it crashed {} times in the last {} minutes", recent, kCrashLoopWindow.count())};
        return {};
    }

    std::vector<std::chrono::system_clock::time_point> CrashTimes(const std::filesystem::path& folder)
    {
        std::vector<std::chrono::system_clock::time_point> times;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        {
            if (entry.path().extension() != L".dmp")
                continue;
            const auto written = entry.last_write_time(error);
            if (!error)
                times.push_back(std::chrono::clock_cast<std::chrono::system_clock>(written));
        }
        return times;
    }

    void ApplySafeMode(AppConfig& config)
    {
        auto& options               = config.engine;
        options.safeMode            = true;
        options.layoutName          = "grid";
        options.portraitLayoutName  = "";
        options.themeName           = "windows-default";
        options.keymapName          = "windows";
        options.input.mouseTriggers = {};
        options.devices             = {};
        config.automation           = false; // no plugins in safe mode
        config.activeProfile.clear();
        config.profiles = {};
    }
}
