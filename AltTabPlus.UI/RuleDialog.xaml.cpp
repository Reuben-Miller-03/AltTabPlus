#include "pch.h"

#include "RuleDialog.xaml.h"
#if __has_include("RuleDialog.g.cpp")
#include "RuleDialog.g.cpp"
#endif

#include <cmath>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Engine/AppRules.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
namespace Customization = ::AltTabPlus::Customization;
namespace Settings      = ::AltTabPlus::Settings;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;

namespace winrt::AltTabPlus_UI::implementation
{
    void RuleDialog::Load(const Customization::AppRule& rule, bool isNew)
    {
        m_rule = rule;
        Title(box_value(isNew ? Tr("rules.newTitle", L"New rule") : Tr("rules.editTitle", L"Edit rule")));
        NameBox().Text(ToUtf16(rule.name));
        ProcessBox().Text(ToUtf16(rule.match.process));
        PathBox().Text(ToUtf16(rule.match.path));
        AumidBox().Text(ToUtf16(rule.match.aumid));
        ClassBox().Text(ToUtf16(rule.match.windowClass));
        TitleBox().Text(ToUtf16(rule.match.title));
        HideBox().IsChecked(rule.hide);
        AlwaysShowBox().IsChecked(rule.alwaysShow);
        PassAltTabBox().IsChecked(rule.passAltTab);
        PinBox().IsChecked(rule.pin);
        GroupBox().Text(ToUtf16(rule.group));
        DisplayNameBox().Text(ToUtf16(rule.displayName));
        IconBox().Text(ToUtf16(rule.icon));
        AccentBox().Text(ToUtf16(rule.accent));
        PositionBox().Value(rule.position > 0 ? rule.position : std::nan(""));
    }

    Customization::AppRule RuleDialog::Read()
    {
        Customization::AppRule edited = m_rule;
        edited.name                   = ToUtf8(NameBox().Text());
        edited.match.process          = ToUtf8(ProcessBox().Text());
        edited.match.path             = ToUtf8(PathBox().Text());
        edited.match.aumid            = ToUtf8(AumidBox().Text());
        edited.match.windowClass      = ToUtf8(ClassBox().Text());
        edited.match.title            = ToUtf8(TitleBox().Text());
        edited.hide                   = HideBox().IsChecked().Value();
        edited.alwaysShow             = AlwaysShowBox().IsChecked().Value();
        edited.passAltTab             = PassAltTabBox().IsChecked().Value();
        edited.pin                    = PinBox().IsChecked().Value();
        edited.group                  = ToUtf8(GroupBox().Text());
        edited.displayName            = ToUtf8(DisplayNameBox().Text());
        edited.icon                   = ToUtf8(IconBox().Text());
        edited.accent                 = ToUtf8(AccentBox().Text());
        const double place            = PositionBox().Value();
        edited.position               = std::isnan(place) || place < 1 ? 0 : static_cast<int>(place);
        return edited;
    }

    // Checks through the same reader and compiler the app uses; an error keeps the dialog open.
    void RuleDialog::OnSave(ContentDialog const&, ContentDialogButtonClickEventArgs const& args)
    {
        Customization::RulesDocument single;
        single.rules.push_back(Read());
        std::vector<Settings::ValidationIssue> issues;
        const auto parsed = Customization::ParseRules(Customization::RulesToJson(single), &issues);
        ::AltTabPlus::Engine::AppRules::Compile(parsed, &issues);
        for (const auto& issue : issues)
        {
            if (issue.severity == Settings::ValidationIssue::Severity::Error)
            {
                ErrorText().Text(L"⛔ " + ToUtf16(issue.message));
                ErrorText().Visibility(Visibility::Visible);
                args.Cancel(true);
                return;
            }
        }
    }
}
