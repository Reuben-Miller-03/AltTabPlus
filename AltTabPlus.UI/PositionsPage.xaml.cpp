#include "pch.h"

#include "PositionsPage.xaml.h"
#if __has_include("PositionsPage.g.cpp")
#include "PositionsPage.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Engine/WindowActions.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "SettingsUi.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Windows::Foundation::IInspectable;
namespace Engine = ::AltTabPlus::Engine;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        constexpr const char* kKey = "windows.positions";

        // The position filled in on a small monitor.
        Border Miniature(const Engine::CustomPosition& position)
        {
            constexpr double kWidth  = 48;
            constexpr double kHeight = 27;
            Border screen;
            screen.Style(::AltTabPlus::UI::AppStyle(L"SettingsMonitorStyle"));
            screen.Width(kWidth + 2);
            screen.Height(kHeight + 2);
            Canvas canvas;
            Border window;
            window.Style(::AltTabPlus::UI::AppStyle(L"SettingsMonitorWindowStyle"));
            window.Width(position.width * kWidth);
            window.Height(position.height * kHeight);
            Canvas::SetLeft(window, position.x * kWidth);
            Canvas::SetTop(window, position.y * kHeight);
            canvas.Children().Append(window);
            screen.Child(canvas);
            Automation::AutomationProperties::SetAccessibilityView(screen, Automation::Peers::AccessibilityView::Raw);
            return screen;
        }
    }

    void PositionsPage::Attach(::AltTabPlus::UI::SettingsHost& host)
    {
        m_host = &host;
        if (const auto* definition = host.Registry().Find(kKey))
        {
            const std::string id = std::string("setting.") + kKey;
            AddCard().Header(Tr(id + ".name", ToUtf16(definition->displayName)));
            AddCard().Description(Tr(id + ".description", ToUtf16(definition->description)));
            if (const wchar_t glyph = ::AltTabPlus::Settings::SettingIconGlyph(definition->icon))
                AddCard().Glyph(hstring(std::wstring(1, glyph)));
        }
        m_shown = {"?"}; // so the first Refresh fills the list
        Refresh();
    }

    void PositionsPage::Refresh()
    {
        if (!m_host)
            return;
        const auto all = m_host->Editor().Values().GetStringList(kKey);
        if (all == m_shown)
            return;
        m_shown = all;
        Positions().Children().Clear();
        for (int i = 0; i < static_cast<int>(all.size()); ++i)
        {
            // One the settings file has wrong is still shown, so it can be put right or removed.
            const auto parsed       = Engine::ParsePosition(all[static_cast<std::size_t>(i)]);
            const auto position     = parsed.value_or(Engine::CustomPosition{all[static_cast<std::size_t>(i)]});
            const std::wstring name = ToUtf16(position.name);

            Border card;
            card.Style(::AltTabPlus::UI::AppStyle(L"SettingsAppRowStyle"));
            Grid row;
            row.ColumnSpacing(16);
            ColumnDefinition pictureColumn, textColumn, buttonColumn;
            pictureColumn.Width({0, GridUnitType::Auto});
            buttonColumn.Width({0, GridUnitType::Auto});
            row.ColumnDefinitions().Append(pictureColumn);
            row.ColumnDefinitions().Append(textColumn);
            row.ColumnDefinitions().Append(buttonColumn);
            row.Children().Append(Miniature(position));
            StackPanel labels;
            labels.VerticalAlignment(VerticalAlignment::Center);
            labels.Children().Append(::AltTabPlus::UI::StyledText(name, L"SettingsCardHeaderStyle"));
            if (!parsed)
                labels.Children().Append(::AltTabPlus::UI::StyledText(
                    Tr("positions.unreadable", L"This one can't be used. Edit it to draw it again."),
                    L"SettingsCardDescriptionStyle"));
            Grid::SetColumn(labels, 1);
            row.Children().Append(labels);

            StackPanel buttons;
            buttons.Style(::AltTabPlus::UI::AppStyle(L"SettingsActionPanelStyle"));
            Button edit;
            edit.Content(box_value(Tr("positions.edit", L"Edit")));
            Automation::AutomationProperties::SetName(edit, Format(Tr("positions.editNamed", L"Edit {0}"), {name}));
            edit.Click(
                [weak = get_weak(), i](auto&&, auto&&)
                {
                    if (const auto self = weak.get())
                        self->Edit(i);
                });
            Button remove;
            remove.Content(box_value(Tr("settings.remove", L"Remove")));
            Automation::AutomationProperties::SetName(remove, Format(Tr("apps.removeNamed", L"Remove {0}"), {name}));
            remove.Click(
                [weak = get_weak(), i](auto&&, auto&&)
                {
                    if (const auto self = weak.get())
                        self->Remove(i);
                });
            buttons.Children().Append(edit);
            buttons.Children().Append(remove);
            Grid::SetColumn(buttons, 2);
            row.Children().Append(buttons);
            card.Child(row);
            Positions().Children().Append(card);
        }
    }

    void PositionsPage::OnAdd(IInspectable const&, RoutedEventArgs const&)
    {
        Edit(-1);
    }

    void PositionsPage::Remove(int index)
    {
        auto all = m_host->Editor().Values().GetStringList(kKey);
        if (index < 0 || index >= static_cast<int>(all.size()))
            return;
        all.erase(all.begin() + index);
        m_host->SetSetting(kKey, all);
    }

    fire_and_forget PositionsPage::Edit(int index)
    {
        auto strong    = get_strong();
        const auto all = m_host->Editor().Values().GetStringList(kKey);
        if (index >= static_cast<int>(all.size()))
            co_return;
        std::vector<std::string> others; // the names that are taken
        for (int i = 0; i < static_cast<int>(all.size()); ++i)
        {
            const auto position = Engine::ParsePosition(all[static_cast<std::size_t>(i)]);
            if (i != index && position)
                others.push_back(position->name);
        }
        Engine::CustomPosition position{{}, 0.2, 0, 0.6, 1};
        if (index >= 0)
            position = Engine::ParsePosition(all[static_cast<std::size_t>(index)]).value_or(position);
        AltTabPlus_UI::PositionDialog dialog;
        dialog.XamlRoot(m_host->Root());
        auto* form = get_self<PositionDialog>(dialog);
        form->Load(position, std::move(others), index < 0);
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary)
            co_return;
        auto changed           = m_host->Editor().Values().GetStringList(kKey); // it may have changed meanwhile
        const std::string text = Engine::FormatPosition(form->Result());
        if (index >= 0 && index < static_cast<int>(changed.size()))
            changed[static_cast<std::size_t>(index)] = text;
        else
            changed.push_back(text);
        m_host->SetSetting(kKey, changed);
    }
}
