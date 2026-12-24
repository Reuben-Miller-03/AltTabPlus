#pragma once

#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    // One per-app rule from rules.json. The "match" fields pick windows
    // (empty = any; every non-empty one must match): process name, exe path, AppUserModelID and
    // window class take '*'/'?' wildcards, the title is a regex. The rest are actions; unset ones
    // do nothing, so several rules can add different things to the same window (for each action
    // the first matching rule that sets it wins).
    struct AppRule
    {
        std::string name; // shown in the rules editor
        bool enabled = true;

        struct Match
        {
            std::string process; // "chrome.exe", "*code*.exe"
            std::string path;    // "C:\\Games\\*"
            std::string aumid;
            std::string windowClass;
            std::string title; // regex
            bool Empty() const noexcept
            {
                return process.empty() && path.empty() && aumid.empty() && windowClass.empty() && title.empty();
            }
        } match;

        bool hide       = false; // never in the switcher
        bool alwaysShow = false; // shown even if Windows' rules would leave it out (tool windows, popups)
        bool passAltTab = false; // while it's in front, Alt+Tab goes to Windows (needs a plain process name)
        bool pin        = false; // pinned to the front of the list
        std::string group;       // with layouts grouped by app: put it in this group instead
        std::string displayName; // instead of the app's name
        std::string icon;        // .ico, .exe or .dll to take the icon from
        std::string accent;      // "#RRGGBB" card tint
        int position = 0;        // fixed place in the list, 1 = first (0 = none)
    };

    struct RulesDocument
    {
        std::vector<AppRule> rules;
    };

    // Reads rules.json. Bad fields are reported (JSON-pointer paths) and left unset; a rule with
    // no match conditions is reported and disabled, since it would apply to every window.
    RulesDocument ParseRules(const Settings::Json& json, std::vector<Settings::ValidationIssue>* issues = nullptr);
    Settings::Json RulesToJson(const RulesDocument& document);
    // JSON Schema of rules.json, generated from ParseRules.
    Settings::Json RulesJsonSchema();
}
