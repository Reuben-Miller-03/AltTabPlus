#include "pch.h"

#include "ProfileDialog.xaml.h"
#if __has_include("ProfileDialog.g.cpp")
#include "ProfileDialog.g.cpp"
#endif

#include <cmath>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.WindowModel/Desktops.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
namespace Customization = ::AltTabPlus::Customization;
namespace Settings      = ::AltTabPlus::Settings;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        // {"appearance": {"layout": "row"}} → {"appearance.layout": "row"}, for the form.
        void Flatten(const Settings::Json& json, const std::string& prefix,
                     std::vector<std::pair<std::string, Settings::Json>>& out)
        {
            for (const auto& [key, value] : json.items())
            {
                const std::string path = prefix.empty() ? key : prefix + "." + key;
                if (value.is_object())
                    Flatten(value, path, out);
                else
                    out.emplace_back(path, value);
            }
        }

        // And back.
        void SetDotted(Settings::Json& json, const std::string& key, const Settings::Json& value)
        {
            Settings::Json* at = &json;
            std::size_t start  = 0;
            for (std::size_t dot = key.find('.'); dot != std::string::npos; dot = key.find('.', start))
            {
                const std::string part = key.substr(start, dot - start);
                if (!at->contains(part) || !(*at)[part].is_object())
                    (*at)[part] = Settings::Json::object();
                at    = &(*at)[part];
                start = dot + 1;
            }
            (*at)[key.substr(start)] = value;
        }

        // Text typed for a setting → its JSON value by the setting's type; nullopt if it doesn't fit.
        std::optional<Settings::Json> ValueFor(const Settings::SettingDefinition& definition, const std::wstring& text)
        {
            const std::string value = ToUtf8(text);
            switch (definition.type)
            {
            case Settings::SettingType::Bool:
                if (value == "true" || value == "on" || value == "yes")
                    return Settings::Json(true);
                if (value == "false" || value == "off" || value == "no")
                    return Settings::Json(false);
                return std::nullopt;
            case Settings::SettingType::Int:
                try
                {
                    std::size_t used       = 0;
                    const long long number = std::stoll(value, &used);
                    return used == value.size() ? std::optional<Settings::Json>(number) : std::nullopt;
                }
                catch (...)
                {
                    return std::nullopt;
                }
            default: return Settings::Json(value);
            }
        }

        // Combo box index for "any / yes / no" conditions.
        int FromOptional(const std::optional<bool>& value)
        {
            return !value ? 0 : *value ? 1 : 2;
        }
        std::optional<bool> ToOptional(int selected)
        {
            return selected == 1 ? std::optional(true) : selected == 2 ? std::optional(false) : std::nullopt;
        }

        double FromInt(const std::optional<int>& value)
        {
            return value ? *value : std::nan("");
        }
        std::optional<int> ToInt(double value)
        {
            return std::isnan(value) ? std::nullopt : std::optional(static_cast<int>(value));
        }

        std::wstring FromMinute(const std::optional<int>& minute)
        {
            if (!minute)
                return {};
            wchar_t text[8];
            swprintf_s(text, L"%02d:%02d", *minute / 60, *minute % 60);
            return text;
        }
        // "9:30" → 570. Empty → nullopt; anything else that isn't a time → false.
        bool ToMinute(const std::wstring& text, std::optional<int>& minute)
        {
            minute = std::nullopt;
            if (text.empty())
                return true;
            int hours = 0, minutes = 0;
            wchar_t extra = 0;
            if (swscanf_s(text.c_str(), L"%d:%d%c", &hours, &minutes, &extra, 1) != 2 || hours < 0 || hours > 23 ||
                minutes < 0 || minutes > 59)
                return false;
            minute = hours * 60 + minutes;
            return true;
        }
    }

    void ProfileDialog::Load(const Customization::Profile& profile, const Settings::SettingsRegistry& registry)
    {
        m_profile  = profile;
        m_registry = &registry;
        Title(box_value(Format(Tr("profiles.editTitle", L"Profile {0}"), {ToUtf16(profile.name)})));

        const auto when = profile.when.value_or(Customization::Profile::When{});
        NameBox().Text(ToUtf16(profile.name));
        MinMonitorsBox().Value(FromInt(when.minMonitors));
        MaxMonitorsBox().Value(FromInt(when.maxMonitors));
        PowerBox().SelectedIndex(FromOptional(when.onBattery));
        FromBox().Text(FromMinute(when.fromMinute));
        ToBox().Text(FromMinute(when.toMinute));
        BusyBox().SelectedIndex(FromOptional(when.busy));
        AppBox().Text(ToUtf16(when.app));
        ThemeBox().SelectedIndex(FromOptional(when.darkMode));
        PostureBox().SelectedIndex(FromOptional(when.tablet));

        // Friendly monitor names as hints (device ids, with backslashes, are too long to help).
        std::wstring monitorHint;
        for (const auto& name : ::AltTabPlus::WindowModel::AllMonitorNames())
        {
            if (name.find(L'\\') == std::wstring::npos)
                monitorHint += (monitorHint.empty() ? L"" : L", ") + name;
        }
        MonitorBox().Text(ToUtf16(when.monitor));
        MonitorBox().PlaceholderText(monitorHint.empty() ? L"*U3419W*" : monitorHint);
        const auto first = profile.monitorOverrides.empty() ? Customization::Profile::MonitorOverride{}
                                                            : profile.monitorOverrides.front();
        OverrideMonitorBox().Text(ToUtf16(first.monitor));
        OverrideMonitorBox().PlaceholderText(monitorHint);
        OverrideLayoutBox().Text(ToUtf16(first.layout));
        WorkspaceBox().Text(ToUtf16(profile.workspace));

        m_changes.clear();
        m_keep.clear();
        ChangesPanel().Children().Clear();
        Flatten(profile.settings, "", m_changes);
        for (const auto& [key, value] : m_changes)
        {
            const auto* definition = registry.Find(key);
            CheckBox box;
            box.IsChecked(true);
            box.Content(box_value(
                (definition ? Tr("setting." + key + ".name", ToUtf16(definition->displayName)) : ToUtf16(key)) +
                L" = " + ToUtf16(value.is_string() ? value.get<std::string>() : value.dump())));
            ChangesPanel().Children().Append(box);
            m_keep.push_back(box);
        }
        m_keys.clear();
        AddKeyBox().Items().Clear();
        for (const auto& definition : registry.All())
        {
            if (definition.key == "profiles.active") // a profile can't choose a profile
                continue;
            m_keys.push_back(definition.key);
            AddKeyBox().Items().Append(
                box_value(Tr("setting." + definition.key + ".name", ToUtf16(definition.displayName))));
        }
    }

    std::optional<Customization::Profile> ProfileDialog::Read(std::wstring& error)
    {
        Customization::Profile edited = m_profile;
        edited.name                   = ToUtf8(NameBox().Text());
        Customization::Profile::When when;
        when.minMonitors = ToInt(MinMonitorsBox().Value());
        when.maxMonitors = ToInt(MaxMonitorsBox().Value());
        when.onBattery   = ToOptional(PowerBox().SelectedIndex());
        if (!ToMinute(std::wstring(FromBox().Text()), when.fromMinute) ||
            !ToMinute(std::wstring(ToBox().Text()), when.toMinute))
        {
            error = Tr("profiles.badTime", L"Write times as hours and minutes, like 09:00 or 17:30.");
            return std::nullopt;
        }
        when.busy        = ToOptional(BusyBox().SelectedIndex());
        when.app         = ToUtf8(AppBox().Text());
        when.monitor     = ToUtf8(MonitorBox().Text());
        when.darkMode    = ToOptional(ThemeBox().SelectedIndex());
        when.tablet      = ToOptional(PostureBox().SelectedIndex());
        edited.when      = when.Empty() ? std::nullopt : std::optional(when);
        edited.workspace = ToUtf8(WorkspaceBox().Text());
        edited.monitorOverrides.clear();
        if (!OverrideMonitorBox().Text().empty() && !OverrideLayoutBox().Text().empty())
            edited.monitorOverrides.push_back(
                {ToUtf8(OverrideMonitorBox().Text()), ToUtf8(OverrideLayoutBox().Text())});

        Settings::Json settings = Settings::Json::object();
        for (std::size_t i = 0; i < m_changes.size(); ++i)
        {
            if (m_keep[i].IsChecked().Value())
                SetDotted(settings, m_changes[i].first, m_changes[i].second);
        }
        if (const int added = AddKeyBox().SelectedIndex(); added >= 0 && m_registry)
        {
            const std::string& key = m_keys[static_cast<std::size_t>(added)];
            const auto value       = ValueFor(*m_registry->Find(key), std::wstring(AddValueBox().Text()));
            if (!value)
            {
                error = Format(Tr("profiles.badValueDetail", L"“{0}” doesn't fit that setting."),
                               {std::wstring(AddValueBox().Text())});
                return std::nullopt;
            }
            SetDotted(settings, key, *value);
        }
        edited.settings = std::move(settings);
        return edited;
    }

    // Checks the profile through the reader the app uses; an error keeps the dialog open.
    void ProfileDialog::OnSave(ContentDialog const&, ContentDialogButtonClickEventArgs const& args)
    {
        std::wstring error;
        auto profile = Read(error);
        if (profile && m_registry)
        {
            Customization::ProfilesDocument single;
            single.profiles.push_back(*profile);
            std::vector<Settings::ValidationIssue> issues;
            Customization::ParseProfiles(Customization::ProfilesToJson(single), *m_registry, &issues);
            for (const auto& issue : issues)
            {
                if (issue.severity == Settings::ValidationIssue::Severity::Error)
                {
                    error = ToUtf16(issue.path + ": " + issue.message);
                    break;
                }
            }
        }
        if (!error.empty())
        {
            ErrorText().Text(L"⛔ " + error);
            ErrorText().Visibility(Visibility::Visible);
            args.Cancel(true);
            return;
        }
        m_result = std::move(*profile);
    }
}
