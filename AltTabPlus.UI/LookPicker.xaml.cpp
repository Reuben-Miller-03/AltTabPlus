#include "pch.h"

#include "LookPicker.xaml.h"
#if __has_include("LookPicker.g.cpp")
#include "LookPicker.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "SettingsUi.h"
#include "SwitcherPreview.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Windows::Foundation::IInspectable;
namespace Customization = ::AltTabPlus::Customization;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        constexpr double kTileWidth    = 204; // SettingsLookTileStyle's width and margin
        constexpr double kPictureWidth = 164;
    }

    void LookPicker::Attach(::AltTabPlus::UI::SettingsHost& host, Customization::CatalogKind kind, int rows)
    {
        m_host = &host;
        m_kind = kind;
        m_rows = rows;
        Automation::AutomationProperties::SetName(Tiles(), IsTheme() ? Tr("look.themes", L"Theme")
                                                                     : Tr("look.layouts", L"Layout"));
        const Customization::Catalog catalog(::AltTabPlus::Engine::AppDataFolder());
        for (const auto& name : catalog.Names(kind))
        {
            Tile tile;
            tile.name               = name;
            const std::wstring text = ToUtf16(catalog.DisplayName(kind, name));

            tile.picture = Border();
            tile.picture.Style(::AltTabPlus::UI::AppStyle(L"SettingsTilePictureStyle"));
            Automation::AutomationProperties::SetAccessibilityView(tile.picture,
                                                                   Automation::Peers::AccessibilityView::Raw);
            auto label = ::AltTabPlus::UI::StyledText(text, L"SettingsTileNameStyle");
            Grid::SetRow(label, 1);

            Grid grid;
            RowDefinition pictureRow, labelRow;
            labelRow.Height({0, GridUnitType::Auto});
            grid.RowDefinitions().Append(pictureRow);
            grid.RowDefinitions().Append(labelRow);
            grid.Children().Append(tile.picture);
            grid.Children().Append(label);

            tile.item = GridViewItem();
            tile.item.Style(::AltTabPlus::UI::AppStyle(L"SettingsLookTileStyle"));
            tile.item.Content(grid);
            Automation::AutomationProperties::SetName(tile.item, text);
            ToolTipService::SetToolTip(tile.item, box_value(text)); // a long name is cut short
            m_tiles.push_back(std::move(tile));
        }
        Refresh();
    }

    void LookPicker::Refresh()
    {
        if (!m_host)
            return;
        Arrange();
        const auto& values     = m_host->Editor().Values();
        const std::string look = values.GetString(IsTheme() ? "appearance.layout" : "appearance.theme") + "|" +
                                 values.GetString("appearance.colorMode");
        if (look == m_look)
            return;
        m_look = look;
        for (auto& tile : m_tiles)
            tile.drawn = false;
        DrawNext(++m_drawing);
    }

    void LookPicker::DrawNext(int drawing)
    {
        DispatcherQueue().TryEnqueue(
            Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
            [weak = get_weak(), drawing]
            {
                const auto self = weak.get();
                if (!self || self->m_drawing != drawing || self->m_columns == 0)
                    return; // not laid out yet: Arrange starts it
                const auto list = self->Tiles().Items();
                uint32_t index  = 0;
                const auto next = std::find_if(self->m_tiles.begin(), self->m_tiles.end(), [&](const Tile& each)
                                               { return !each.drawn && list.IndexOf(each.item, index); });
                if (next == self->m_tiles.end())
                    return;
                auto& tile        = *next;
                tile.drawn        = true;
                const auto& all   = self->m_host->Editor().Values();
                const auto theme  = self->IsTheme() ? tile.name : all.GetString("appearance.theme");
                const auto layout = self->IsTheme() ? all.GetString("appearance.layout") : tile.name;
                auto preview      = ::AltTabPlus::UI::LookPreview(
                    {.theme       = theme,
                     .layout      = layout,
                     .colorMode   = all.GetString("appearance.colorMode"),
                     .windows     = self->IsTheme() ? 2u : 0u, // a theme is about colours: larger cards
                     .smallScreen = true},
                    kPictureWidth);
                preview.HorizontalAlignment(HorizontalAlignment::Center);
                preview.VerticalAlignment(VerticalAlignment::Center);
                tile.picture.Child(preview);
                self->DrawNext(drawing);
            });
    }

    void LookPicker::Arrange()
    {
        const std::string current = m_host->Editor().Values().GetString(Key());
        const std::size_t room =
            m_all || m_columns == 0 ? m_tiles.size() : static_cast<std::size_t>(m_columns) * m_rows;
        std::vector<const Tile*> shown;
        for (const auto& tile : m_tiles)
        {
            if (shown.size() < room)
                shown.push_back(&tile);
            else if (tile.name == current) // the one in use always shows
                shown.back() = &tile;
        }
        m_filling = true;
        auto list = Tiles().Items();
        bool same = list.Size() == shown.size();
        for (uint32_t i = 0; same && i < list.Size(); ++i)
            same = list.GetAt(i) == shown[i]->item;
        if (!same)
        {
            list.Clear();
            for (const auto* tile : shown)
                list.Append(tile->item);
        }
        DrawNext(++m_drawing); // tiles that weren't on show may be now
        IInspectable selected{nullptr};
        for (const auto* tile : shown)
        {
            if (tile->name == current)
                selected = tile->item;
        }
        if (Tiles().SelectedItem() != selected)
            Tiles().SelectedItem(selected);
        m_filling = false;

        const bool more = m_all || shown.size() < m_tiles.size();
        AllLink().Visibility(more ? Visibility::Visible : Visibility::Collapsed);
        AllLink().Content(box_value(m_all ? Tr("look.showFewer", L"Show fewer")
                                          : Format(IsTheme() ? Tr("look.showAllThemes", L"Show all {0} themes")
                                                             : Tr("look.showAllLayouts", L"Show all {0} layouts"),
                                                   {std::to_wstring(m_tiles.size())})));
    }

    void LookPicker::OnSizeChanged(IInspectable const&, SizeChangedEventArgs const& args)
    {
        const int columns = std::max(1, static_cast<int>((args.NewSize().Width + 8) / kTileWidth));
        if (columns == m_columns || !m_host)
            return;
        m_columns = columns;
        // After this layout pass: it can't change the list it is measuring.
        DispatcherQueue().TryEnqueue(
            [weak = get_weak()]
            {
                if (const auto self = weak.get())
                    self->Arrange();
            });
    }

    void LookPicker::OnShowAll(IInspectable const&, RoutedEventArgs const&)
    {
        m_all = !m_all;
        Arrange();
    }

    void LookPicker::OnSelectionChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (m_filling || !m_host)
            return;
        const auto selected = Tiles().SelectedItem();
        for (const auto& tile : m_tiles)
        {
            if (selected && tile.item == selected && m_host->Editor().Values().GetString(Key()) != tile.name)
            {
                m_host->SetSetting(Key(), tile.name);
                return;
            }
        }
    }
}
