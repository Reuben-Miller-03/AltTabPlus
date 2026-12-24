#include "AppRules.h"

#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::Engine
{
    using Severity = Settings::ValidationIssue::Severity;

    std::shared_ptr<const AppRules> AppRules::Compile(const Customization::RulesDocument& document,
                                                      std::vector<Settings::ValidationIssue>* issues)
    {
        auto rules = std::make_shared<AppRules>();
        for (std::size_t i = 0; i < document.rules.size(); ++i)
        {
            const auto& rule = document.rules[i];
            if (!rule.enabled || rule.match.Empty())
                continue;
            WindowModel::WindowMatchSpec spec;
            spec.processName       = Common::ToUtf16(rule.match.process);
            spec.exePath           = Common::ToUtf16(rule.match.path);
            spec.appUserModelId    = Common::ToUtf16(rule.match.aumid);
            spec.className         = Common::ToUtf16(rule.match.windowClass);
            spec.titleRegex        = Common::ToUtf16(rule.match.title);
            auto created           = WindowModel::WindowMatcher::Create(std::move(spec));
            const std::string path = "/rules/" + std::to_string(i);
            if (!created.matcher)
            {
                if (issues)
                    issues->push_back({Severity::Error, path + "/match", created.error});
                continue;
            }
            if (rule.passAltTab)
            {
                const bool plainName =
                    !rule.match.process.empty() && rule.match.process.find_first_of("*?") == std::string::npos;
                if (plainName)
                    rules->m_passAltTab.push_back(Common::ToUtf16(rule.match.process));
                else if (issues)
                    issues->push_back({Severity::Warning, path + "/passAltTab",
                                       "only works when the rule matches a plain process name, like \"game.exe\""});
            }
            rules->m_anyAlwaysShow |= rule.alwaysShow;
            rules->m_rules.push_back({std::move(*created.matcher), rule});
        }
        return rules;
    }

    std::shared_ptr<const AppRules> AppRules::Load(const std::filesystem::path& folder,
                                                   std::vector<Settings::ValidationIssue>* issues)
    {
        const auto text = Settings::ReadTextFile(folder / L"rules.json");
        if (!text)
            return std::make_shared<AppRules>();
        auto parsed = Settings::ParseJson(*text);
        if (!parsed)
        {
            if (issues)
                issues->push_back({Severity::Error, "", "rules.json: " + parsed.error});
            return std::make_shared<AppRules>();
        }
        return Compile(Customization::ParseRules(*parsed.value, issues), issues);
    }

    RuleEffects AppRules::For(const WindowModel::WindowInfo& window) const
    {
        RuleEffects effects;
        bool groupSet = false, nameSet = false, iconSet = false, positionSet = false;
        for (const auto& [matcher, rule] : m_rules)
        {
            if (!matcher.Matches(window))
                continue;
            effects.hide |= rule.hide;
            effects.alwaysShow |= rule.alwaysShow;
            effects.pin |= rule.pin;
            if (!groupSet && !rule.group.empty())
            {
                effects.group = Common::ToUtf16(rule.group);
                groupSet      = true;
            }
            if (!nameSet && !rule.displayName.empty())
            {
                effects.displayName = Common::ToUtf16(rule.displayName);
                nameSet             = true;
            }
            if (!iconSet && !rule.icon.empty())
            {
                effects.icon = Common::ToUtf16(rule.icon);
                iconSet      = true;
            }
            if (!effects.accent && !rule.accent.empty())
            {
                if (const auto color = Customization::ParseHexColor(rule.accent))
                    effects.accent = WindowModel::Color{color->r, color->g, color->b};
            }
            if (!positionSet && rule.position > 0)
            {
                effects.position = rule.position;
                positionSet      = true;
            }
        }
        return effects;
    }

    bool AppRules::Hides(const WindowModel::WindowInfo& window) const
    {
        for (const auto& [matcher, rule] : m_rules)
        {
            if (rule.hide && matcher.Matches(window))
                return true;
        }
        return false;
    }

    bool AppRules::AlwaysShows(const WindowModel::WindowInfo& window) const
    {
        for (const auto& [matcher, rule] : m_rules)
        {
            if (rule.alwaysShow && matcher.Matches(window))
                return true;
        }
        return false;
    }

    const Customization::AppRule* AppRules::HidingRule(const WindowModel::WindowInfo& window) const
    {
        for (const auto& [matcher, rule] : m_rules)
        {
            if (rule.hide && matcher.Matches(window))
                return &rule;
        }
        return nullptr;
    }

    const Customization::AppRule* AppRules::AlwaysShowRule(const WindowModel::WindowInfo& window) const
    {
        for (const auto& [matcher, rule] : m_rules)
        {
            if (rule.alwaysShow && matcher.Matches(window))
                return &rule;
        }
        return nullptr;
    }
}
