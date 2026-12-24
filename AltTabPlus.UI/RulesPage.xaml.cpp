#include "pch.h"

#include "RulesPage.xaml.h"
#if __has_include("RulesPage.g.cpp")
#include "RulesPage.g.cpp"
#endif
#if __has_include("RuleEntry.g.cpp")
#include "RuleEntry.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "ListEntry.h"
#include "SettingsFiles.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using Windows::Foundation::IInspectable;
namespace Customization = ::AltTabPlus::Customization;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        // "chrome.exe, title ~ Inbox  →  hide, pin": what a rule matches and does, for the list.
        std::wstring Describe(const Customization::AppRule& rule)
        {
            std::wstring text;
            const auto add = [&](const std::wstring& label, const std::string& value)
            {
                if (value.empty())
                    return;
                if (!text.empty())
                    text += L", ";
                text += label + ToUtf16(value);
            };
            add(L"", rule.match.process);
            add(Tr("settings3.path", L"path "), rule.match.path);
            add(Tr("settings3.app", L"app "), rule.match.aumid);
            add(Tr("settings3.class", L"class "), rule.match.windowClass);
            add(Tr("settings3.title", L"title ~ "), rule.match.title);
            std::wstring actions;
            const auto act = [&](bool on, const std::wstring& name)
            {
                if (on)
                    actions += (actions.empty() ? L"" : L", ") + name;
            };
            act(rule.hide, Tr("rules.does.hide", L"hide"));
            act(rule.alwaysShow, Tr("settings3.alwaysShow", L"always show"));
            act(rule.passAltTab, Tr("settings3.windowsAltTab", L"Windows' Alt+Tab"));
            act(rule.pin, Tr("rules.does.pin", L"pin"));
            act(!rule.group.empty(), Tr("rules.does.group", L"group"));
            act(!rule.displayName.empty(), Tr("rules.does.rename", L"rename"));
            act(!rule.icon.empty(), Tr("rules.does.icon", L"icon"));
            act(!rule.accent.empty(), Tr("rules.does.colour", L"colour"));
            act(rule.position > 0, Tr("settings3.fixedPlace", L"fixed place"));
            return text + (actions.empty() ? L"" : L"  →  " + actions);
        }

        // "Edit: Hide Teams notifications".
        hstring Named(const std::wstring& pattern, const std::wstring& title)
        {
            return hstring(Format(pattern, {title}));
        }

        int IndexOf(IInspectable const& sender)
        {
            const auto entry = sender.as<FrameworkElement>().DataContext().try_as<AltTabPlus_UI::RuleEntry>();
            return entry ? entry.Index() : -1;
        }
    }

    hstring RuleEntry::ToggleName() const
    {
        return Named(Tr("rules.name.toggle", L"{0} is on"), m_fields.title);
    }
    hstring RuleEntry::StateText() const
    {
        return hstring(m_fields.isOn ? Tr("switch.on", L"On") : Tr("switch.off", L"Off"));
    }
    hstring RuleEntry::EditName() const
    {
        return Named(Tr("rules.name.edit", L"Edit: {0}"), m_fields.title);
    }
    hstring RuleEntry::UpName() const
    {
        return Named(Tr("rules.name.up", L"Move up: {0}"), m_fields.title);
    }
    hstring RuleEntry::DownName() const
    {
        return Named(Tr("rules.name.down", L"Move down: {0}"), m_fields.title);
    }
    hstring RuleEntry::DeleteName() const
    {
        return Named(Tr("rules.name.delete", L"Delete: {0}"), m_fields.title);
    }

    void RulesPage::Attach(::AltTabPlus::UI::SettingsHost& host)
    {
        m_host = &host;
        Refresh();
    }

    void RulesPage::Refresh()
    {
        const auto document = ::AltTabPlus::UI::LoadRulesFile();
        auto list           = ::AltTabPlus::UI::NewEntryList();
        const auto count    = static_cast<int>(document.rules.size());
        for (int i = 0; i < count; ++i)
        {
            const auto& rule = document.rules[static_cast<std::size_t>(i)];
            list.Append(make<RuleEntry>(RuleEntry::Fields{
                .index       = i,
                .title       = rule.name.empty() ? Format(Tr("rules.unnamed", L"Rule {0}"), {std::to_wstring(i + 1)})
                                                 : ToUtf16(rule.name),
                .detail      = Describe(rule),
                .isOn        = rule.enabled,
                .canMoveUp   = i > 0,
                .canMoveDown = i + 1 < count,
            }));
        }
        RuleList().ItemsSource(list);
    }

    void RulesPage::Save(const Customization::RulesDocument& document, bool refresh)
    {
        std::string error;
        if (!::AltTabPlus::UI::SaveRulesFile(document, &error))
        {
            if (m_host)
                m_host->Notify(false, Tr("settings3.rulesJsonCouldnTBe", L"The rules couldn't be saved"),
                               ToUtf16(error));
            return;
        }
        if (refresh)
            Refresh();
    }

    // Also raised when the template first sets IsOn; then the file already agrees.
    void RulesPage::OnToggled(IInspectable const& sender, RoutedEventArgs const&)
    {
        const int index = IndexOf(sender);
        auto document   = ::AltTabPlus::UI::LoadRulesFile();
        if (index < 0 || index >= static_cast<int>(document.rules.size()))
            return;
        const bool on = sender.as<ToggleSwitch>().IsOn();
        auto& rule    = document.rules[static_cast<std::size_t>(index)];
        if (rule.enabled == on)
            return;
        rule.enabled = on;
        // The rows are immutable: keep the word beside this switch in step.
        if (const auto row = Media::VisualTreeHelper::GetParent(sender.as<DependencyObject>()).try_as<Panel>())
            row.Children().GetAt(0).as<TextBlock>().Text(on ? Tr("switch.on", L"On") : Tr("switch.off", L"Off"));
        Save(document, false);
    }

    void RulesPage::OnEdit(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const int index = IndexOf(sender); index >= 0)
            EditRule(index);
    }

    void RulesPage::OnMoveUp(IInspectable const& sender, RoutedEventArgs const&)
    {
        Move(sender, -1);
    }

    void RulesPage::OnMoveDown(IInspectable const& sender, RoutedEventArgs const&)
    {
        Move(sender, +1);
    }

    void RulesPage::Move(IInspectable const& sender, int by)
    {
        const int index = IndexOf(sender);
        auto document   = ::AltTabPlus::UI::LoadRulesFile();
        const int other = index + by;
        const int count = static_cast<int>(document.rules.size());
        if (index < 0 || index >= count || other < 0 || other >= count)
            return;
        std::swap(document.rules[static_cast<std::size_t>(index)], document.rules[static_cast<std::size_t>(other)]);
        Save(document, true);
    }

    void RulesPage::OnDelete(IInspectable const& sender, RoutedEventArgs const&)
    {
        const int index = IndexOf(sender);
        auto document   = ::AltTabPlus::UI::LoadRulesFile();
        if (index < 0 || index >= static_cast<int>(document.rules.size()))
            return;
        document.rules.erase(document.rules.begin() + index);
        Save(document, true);
    }

    void RulesPage::OnAdd(IInspectable const&, RoutedEventArgs const&)
    {
        EditRule(-1);
    }

    fire_and_forget RulesPage::EditRule(int index)
    {
        if (!m_host)
            co_return;
        auto strong         = get_strong();
        auto document       = ::AltTabPlus::UI::LoadRulesFile();
        const bool existing = index >= 0 && static_cast<std::size_t>(index) < document.rules.size();
        AltTabPlus_UI::RuleDialog dialog;
        dialog.XamlRoot(m_host->Root());
        auto* form = get_self<RuleDialog>(dialog);
        form->Load(existing ? document.rules[static_cast<std::size_t>(index)] : Customization::AppRule{}, !existing);
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary)
            co_return;
        document = ::AltTabPlus::UI::LoadRulesFile(); // it may have changed meanwhile
        if (existing && static_cast<std::size_t>(index) < document.rules.size())
            document.rules[static_cast<std::size_t>(index)] = form->Read();
        else
            document.rules.push_back(form->Read());
        Save(document, true);
    }
}
