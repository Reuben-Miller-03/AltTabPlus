#include "pch.h"

#include "ProfilesPage.xaml.h"
#if __has_include("ProfilesPage.g.cpp")
#include "ProfilesPage.g.cpp"
#endif

#include <shellapi.h>

#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Schemas.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "SettingsFiles.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using Windows::Foundation::IInspectable;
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
        // "Automatically when: 2+ monitors, on battery, 22:00–07:00, game.exe in front".
        std::wstring DescribeWhen(const Customization::Profile& profile)
        {
            if (!profile.when)
                return Tr("profiles.when.manual", L"Only when chosen above");
            const auto& when = *profile.when;
            std::wstring text;
            const auto add    = [&](const std::wstring& part) { text += (text.empty() ? L"" : L", ") + part; };
            const auto number = [](int value) { return std::to_wstring(value); };
            if (when.minMonitors && when.maxMonitors && *when.minMonitors == *when.maxMonitors)
                add(Format(Tr("profiles.when.monitors", L"{0} monitor(s)"), {number(*when.minMonitors)}));
            else
            {
                if (when.minMonitors)
                    add(Format(Tr("profiles.when.minMonitors", L"{0}+ monitors"), {number(*when.minMonitors)}));
                if (when.maxMonitors)
                    add(Format(Tr("profiles.when.maxMonitors", L"at most {0} monitor(s)"),
                               {number(*when.maxMonitors)}));
            }
            if (when.onBattery)
                add(*when.onBattery ? Tr("profiles.when.battery", L"on battery")
                                    : Tr("profiles.when.plugged", L"plugged in"));
            if (when.fromMinute && when.toMinute)
            {
                wchar_t range[32];
                swprintf_s(range, L"%02d:%02d–%02d:%02d", *when.fromMinute / 60, *when.fromMinute % 60,
                           *when.toMinute / 60, *when.toMinute % 60);
                add(range);
            }
            if (when.busy)
                add(*when.busy ? Tr("profiles.when.busy", L"presenting or busy")
                               : Tr("profiles.when.notBusy", L"not busy"));
            if (!when.app.empty())
                add(Format(Tr("profiles.when.app", L"{0} in front"), {ToUtf16(when.app)}));
            if (!when.monitor.empty())
                add(Format(Tr("profiles.when.monitor", L"monitor {0} connected"), {ToUtf16(when.monitor)}));
            if (when.darkMode)
                add(*when.darkMode ? Tr("profiles.when.dark", L"dark mode") : Tr("profiles.when.light", L"light mode"));
            if (when.tablet)
                add(*when.tablet ? Tr("profiles.when.tablet", L"used as a tablet")
                                 : Tr("profiles.when.laptop", L"used as a laptop"));
            return Format(Tr("profiles.when.auto", L"Automatically when: {0}"), {text});
        }

        int IndexOf(IInspectable const& sender)
        {
            const auto entry = sender.as<FrameworkElement>().DataContext().try_as<AltTabPlus_UI::ListEntry>();
            return entry ? std::stoi(std::wstring(entry.Id())) : -1;
        }
    }

    void ProfilesPage::Attach(::AltTabPlus::UI::SettingsHost& host)
    {
        m_host = &host;
        Refresh();
    }

    void ProfilesPage::Refresh()
    {
        if (!m_host)
            return;
        const auto& registry = m_host->Registry();
        const auto document  = ::AltTabPlus::UI::LoadProfilesFile(registry);
        auto list            = ::AltTabPlus::UI::NewEntryList();
        for (std::size_t i = 0; i < document.profiles.size(); ++i)
        {
            const auto& profile = document.profiles[i];
            int changed         = 0;
            const Settings::SettingsValues values(registry, profile.settings);
            for (const auto& definition : registry.All())
            {
                if (!values.IsDefault(definition.key))
                    ++changed;
            }
            std::wstring detail =
                DescribeWhen(profile) + L". " +
                Format(Tr("profiles.changes", L"Changes {0} setting(s)."), {std::to_wstring(changed)});
            if (!profile.monitorOverrides.empty())
                detail += L" " + Format(Tr("profiles.monitorLayout", L"Layout {0} on monitor {1}."),
                                        {ToUtf16(profile.monitorOverrides.front().layout),
                                         ToUtf16(profile.monitorOverrides.front().monitor)});
            const std::wstring name = ToUtf16(profile.name);
            list.Append(::AltTabPlus::UI::MakeListEntry({
                .id               = std::to_wstring(i),
                .title            = name,
                .detail           = detail,
                .action           = Tr("profiles.edit", L"Edit…"),
                .actionName       = Format(Tr("profiles.editNamed", L"Edit {0}"), {name}),
                .secondAction     = Tr("profiles.delete", L"Delete"),
                .secondActionName = Format(Tr("profiles.deleteNamed", L"Delete {0}"), {name}),
            }));
        }
        ProfileList().ItemsSource(list);
        EditJsonButton().Visibility(document.profiles.empty() ? Visibility::Collapsed : Visibility::Visible);
        TestCard().Visibility(document.profiles.empty() ? Visibility::Collapsed : Visibility::Visible);
        if (document.profiles.empty())
            return;

        // Which profile would be used now, and why the others aren't.
        const auto conditions    = ::AltTabPlus::Engine::QuerySystemConditions();
        const std::string chosen = ::AltTabPlus::Engine::LoadAppConfig().chosenProfile;
        std::wstring verdicts;
        for (const auto& verdict : Customization::TestProfiles(document, conditions, chosen))
        {
            std::wstring line = ToUtf16(verdict.name) + L": ";
            if (verdict.wins)
                line += verdict.chosen ? Tr("profiles.inUseChosen", L"in use (chosen above)")
                                       : Tr("profiles.inUseAuto", L"in use (its conditions hold)");
            else if (!verdict.automatic)
                line += Tr("profiles.onlyChosen", L"only when chosen");
            else if (verdict.holds)
                line += Tr("profiles.earlierWins", L"its conditions hold, but an earlier profile wins");
            else
            {
                std::wstring failing;
                for (const auto& name : verdict.failing)
                    failing += (failing.empty() ? L"" : L", ") + ToUtf16(name);
                line += Format(Tr("profiles.notNow", L"not now ({0})"), {failing});
            }
            verdicts += line + L"\n";
        }
        std::wstring monitors;
        for (const auto& name : conditions.monitorNames)
            monitors += (monitors.empty() ? L"" : L"; ") + name;
        verdicts += Format(Tr("profiles.monitorsNow", L"Monitors now: {0}"), {monitors.empty() ? L"-" : monitors});
        TestCard().Description(verdicts);
    }

    bool ProfilesPage::Save(const Customization::ProfilesDocument& document)
    {
        std::string error;
        if (!::AltTabPlus::UI::SaveProfilesFile(document, &error))
        {
            m_host->Notify(false, Tr("profiles.notSaved", L"The profiles couldn't be saved"), ToUtf16(error));
            return false;
        }
        m_host->RedrawPage();
        return true;
    }

    void ProfilesPage::OnEdit(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const int index = IndexOf(sender); index >= 0)
            EditProfile(index);
    }

    void ProfilesPage::OnDelete(IInspectable const& sender, RoutedEventArgs const&)
    {
        const int index = IndexOf(sender);
        auto document   = ::AltTabPlus::UI::LoadProfilesFile(m_host->Registry());
        if (index < 0 || index >= static_cast<int>(document.profiles.size()))
            return;
        document.profiles.erase(document.profiles.begin() + index);
        Save(document);
    }

    void ProfilesPage::OnNew(IInspectable const&, RoutedEventArgs const&)
    {
        NewProfile();
    }

    // Writes the schemas first, so editors that read them offer completion.
    void ProfilesPage::OnEditJson(IInspectable const&, RoutedEventArgs const&)
    {
        ::AltTabPlus::Input::CommandRegistry commands;
        ::AltTabPlus::Input::RegisterBuiltInCommands(commands);
        Customization::WriteSchemas(::AltTabPlus::Engine::AppDataFolder(), m_host->Registry(), commands);
        const auto path = ::AltTabPlus::UI::ProfilesPath();
        if (!std::filesystem::exists(path))
            ::AltTabPlus::UI::SaveProfilesFile({}, nullptr);
        ::AltTabPlus::Common::OpenAsUser(path);
    }

    fire_and_forget ProfilesPage::EditProfile(int index)
    {
        auto strong         = get_strong();
        const auto document = ::AltTabPlus::UI::LoadProfilesFile(m_host->Registry());
        if (index < 0 || index >= static_cast<int>(document.profiles.size()))
            co_return;
        AltTabPlus_UI::ProfileDialog dialog;
        dialog.XamlRoot(m_host->Root());
        auto* form = get_self<ProfileDialog>(dialog);
        form->Load(document.profiles[static_cast<std::size_t>(index)], m_host->Registry());
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary)
            co_return;

        // Check the whole file the way the app reads it (e.g. two profiles with one name).
        auto changed = ::AltTabPlus::UI::LoadProfilesFile(m_host->Registry()); // it may have changed meanwhile
        if (static_cast<std::size_t>(index) < changed.profiles.size())
            changed.profiles[static_cast<std::size_t>(index)] = form->Result();
        else
            changed.profiles.push_back(form->Result());
        std::vector<Settings::ValidationIssue> issues;
        const auto checked =
            Customization::ParseProfiles(Customization::ProfilesToJson(changed), m_host->Registry(), &issues);
        for (const auto& issue : issues)
        {
            if (issue.severity == Settings::ValidationIssue::Severity::Error)
            {
                m_host->Notify(false, Tr("profiles.notValid", L"The profile wasn't saved"),
                               ToUtf16(issue.path + ": " + issue.message));
                co_return;
            }
        }
        if (Save(checked))
            m_host->Notify(true, Tr("profiles.saved", L"Profile saved"), L"");
    }

    // Saves the settings that differ from the defaults as a new profile, chosen by hand.
    fire_and_forget ProfilesPage::NewProfile()
    {
        auto strong = get_strong();
        AltTabPlus_UI::NewProfileDialog dialog;
        dialog.XamlRoot(m_host->Root());
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary)
            co_return;
        const std::string name = ToUtf8(dialog.ProfileName());
        if (name.empty())
            co_return;

        auto document = ::AltTabPlus::UI::LoadProfilesFile(m_host->Registry());
        Customization::Profile profile;
        profile.name     = name;
        profile.settings = m_host->Editor().Values().ChangedValues();
        profile.settings.erase("$schema");
        profile.settings.erase("version");
        profile.settings.erase("profiles"); // a profile can't choose a profile
        document.profiles.push_back(std::move(profile));
        if (Save(document))
            m_host->Notify(true, Tr("settings3.profileCreated", L"Profile created"), ToUtf16(name));
    }
}
