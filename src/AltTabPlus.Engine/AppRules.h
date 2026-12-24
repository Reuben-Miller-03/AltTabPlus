#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Color.h"
#include "AltTabPlus.Customization/Rules.h"
#include "AltTabPlus.WindowModel/Icons.h"
#include "AltTabPlus.WindowModel/WindowMatcher.h"

namespace AltTabPlus::Engine
{
    // What the per-app rules say about one window. Each field comes from the first enabled
    // rule that matches and sets it.
    struct RuleEffects
    {
        bool hide       = false;
        bool alwaysShow = false;
        bool pin        = false;
        std::wstring group;
        std::wstring displayName;
        std::wstring icon;
        std::optional<WindowModel::Color> accent; // card tint
        int position = 0;
    };

    // rules.json compiled into window matchers. Immutable once built,
    // so the engine shares one between the tracker and the switcher.
    class AppRules
    {
    public:
        AppRules() = default;
        // Rules that can't be compiled (a bad title regex) are skipped and reported.
        static std::shared_ptr<const AppRules> Compile(const Customization::RulesDocument& document,
                                                       std::vector<Settings::ValidationIssue>* issues = nullptr);
        // Reads <folder>/rules.json (none = no rules).
        static std::shared_ptr<const AppRules> Load(const std::filesystem::path& folder,
                                                    std::vector<Settings::ValidationIssue>* issues = nullptr);

        RuleEffects For(const WindowModel::WindowInfo& window) const;
        bool Hides(const WindowModel::WindowInfo& window) const;
        bool AlwaysShows(const WindowModel::WindowInfo& window) const;
        // The first rule that hides / always shows the window, or null (for diagnostics).
        const Customization::AppRule* HidingRule(const WindowModel::WindowInfo& window) const;
        const Customization::AppRule* AlwaysShowRule(const WindowModel::WindowInfo& window) const;
        bool AnyAlwaysShow() const noexcept { return m_anyAlwaysShow; }
        bool Empty() const noexcept { return m_rules.empty(); }

        // Process names whose rule passes Alt+Tab to Windows (the keyboard hook can only check
        // the foreground window's process name, quickly).
        const std::vector<std::wstring>& PassAltTabProcesses() const noexcept { return m_passAltTab; }

    private:
        struct Compiled
        {
            WindowModel::WindowMatcher matcher;
            Customization::AppRule rule;
        };
        std::vector<Compiled> m_rules;
        std::vector<std::wstring> m_passAltTab;
        bool m_anyAlwaysShow = false;
    };
}
