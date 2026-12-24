#include "pch.h"

#include "SettingCard.xaml.h"
#if __has_include("SettingCard.g.cpp")
#include "SettingCard.g.cpp"
#endif

#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

#include "AltTabPlus.Common/Localization.h"
#include "SettingsUi.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using Windows::Foundation::IInspectable;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        DependencyProperty g_header{nullptr};
        DependencyProperty g_description{nullptr};
        DependencyProperty g_note{nullptr};
        DependencyProperty g_badge{nullptr};
        DependencyProperty g_action{nullptr};
        DependencyProperty g_isResetVisible{nullptr};
        DependencyProperty g_glyph{nullptr};
        DependencyProperty g_items{nullptr};
        DependencyProperty g_isExpanded{nullptr};
        DependencyProperty g_isNested{nullptr};
    }

    void SettingCard::EnsureProperties()
    {
        if (g_header)
            return;
        const auto owner   = xaml_typename<AltTabPlus_UI::SettingCard>();
        const auto changed = PropertyChangedCallback{&SettingCard::OnChanged};
        g_header           = DependencyProperty::Register(L"Header", xaml_typename<hstring>(), owner,
                                                          PropertyMetadata{box_value(hstring()), changed});
        g_description      = DependencyProperty::Register(L"Description", xaml_typename<hstring>(), owner,
                                                          PropertyMetadata{box_value(hstring()), changed});
        g_note             = DependencyProperty::Register(L"Note", xaml_typename<hstring>(), owner,
                                                          PropertyMetadata{box_value(hstring()), changed});
        g_badge            = DependencyProperty::Register(L"Badge", xaml_typename<hstring>(), owner,
                                                          PropertyMetadata{box_value(hstring()), changed});
        g_action           = DependencyProperty::Register(L"Action", xaml_typename<IInspectable>(), owner,
                                                          PropertyMetadata{nullptr, changed});
        g_isResetVisible   = DependencyProperty::Register(L"IsResetVisible", xaml_typename<bool>(), owner,
                                                          PropertyMetadata{box_value(false)});
        g_glyph            = DependencyProperty::Register(L"Glyph", xaml_typename<hstring>(), owner,
                                                          PropertyMetadata{box_value(hstring()), changed});
        g_items            = DependencyProperty::Register(L"Items", xaml_typename<IInspectable>(), owner,
                                                          PropertyMetadata{nullptr, changed});
        g_isExpanded       = DependencyProperty::Register(L"IsExpanded", xaml_typename<bool>(), owner,
                                                          PropertyMetadata{box_value(false), changed});
        g_isNested         = DependencyProperty::Register(L"IsNested", xaml_typename<bool>(), owner,
                                                          PropertyMetadata{box_value(false), changed});
    }

    SettingCard::SettingCard()
    {
        EnsureProperties();
        Loaded(
            [this](auto&&, auto&&)
            {
                m_loaded = true;
                Update();
            });
    }

    DependencyProperty SettingCard::HeaderProperty()
    {
        EnsureProperties();
        return g_header;
    }
    DependencyProperty SettingCard::DescriptionProperty()
    {
        EnsureProperties();
        return g_description;
    }
    DependencyProperty SettingCard::NoteProperty()
    {
        EnsureProperties();
        return g_note;
    }
    DependencyProperty SettingCard::BadgeProperty()
    {
        EnsureProperties();
        return g_badge;
    }
    DependencyProperty SettingCard::ActionProperty()
    {
        EnsureProperties();
        return g_action;
    }
    DependencyProperty SettingCard::IsResetVisibleProperty()
    {
        EnsureProperties();
        return g_isResetVisible;
    }

    DependencyProperty SettingCard::GlyphProperty()
    {
        EnsureProperties();
        return g_glyph;
    }
    DependencyProperty SettingCard::ItemsProperty()
    {
        EnsureProperties();
        return g_items;
    }
    DependencyProperty SettingCard::IsExpandedProperty()
    {
        EnsureProperties();
        return g_isExpanded;
    }
    DependencyProperty SettingCard::IsNestedProperty()
    {
        EnsureProperties();
        return g_isNested;
    }

    hstring SettingCard::Glyph() const
    {
        return unbox_value_or<hstring>(GetValue(g_glyph), hstring());
    }
    void SettingCard::Glyph(hstring const& value)
    {
        SetValue(g_glyph, box_value(value));
    }
    IInspectable SettingCard::Items() const
    {
        return GetValue(g_items);
    }
    void SettingCard::Items(IInspectable const& value)
    {
        SetValue(g_items, value);
    }
    bool SettingCard::IsExpanded() const
    {
        return unbox_value_or<bool>(GetValue(g_isExpanded), false);
    }
    void SettingCard::IsExpanded(bool value)
    {
        SetValue(g_isExpanded, box_value(value));
    }
    bool SettingCard::IsNested() const
    {
        return unbox_value_or<bool>(GetValue(g_isNested), false);
    }
    void SettingCard::IsNested(bool value)
    {
        SetValue(g_isNested, box_value(value));
    }

    hstring SettingCard::Header() const
    {
        return unbox_value_or<hstring>(GetValue(g_header), hstring());
    }
    void SettingCard::Header(hstring const& value)
    {
        SetValue(g_header, box_value(value));
    }
    hstring SettingCard::Description() const
    {
        return unbox_value_or<hstring>(GetValue(g_description), hstring());
    }
    void SettingCard::Description(hstring const& value)
    {
        SetValue(g_description, box_value(value));
    }
    hstring SettingCard::Note() const
    {
        return unbox_value_or<hstring>(GetValue(g_note), hstring());
    }
    void SettingCard::Note(hstring const& value)
    {
        SetValue(g_note, box_value(value));
    }
    hstring SettingCard::Badge() const
    {
        return unbox_value_or<hstring>(GetValue(g_badge), hstring());
    }
    void SettingCard::Badge(hstring const& value)
    {
        SetValue(g_badge, box_value(value));
    }
    IInspectable SettingCard::Action() const
    {
        return GetValue(g_action);
    }
    void SettingCard::Action(IInspectable const& value)
    {
        SetValue(g_action, value);
    }
    bool SettingCard::IsResetVisible() const
    {
        return unbox_value_or<bool>(GetValue(g_isResetVisible), false);
    }
    void SettingCard::IsResetVisible(bool value)
    {
        SetValue(g_isResetVisible, box_value(value));
    }

    void SettingCard::OnChanged(DependencyObject const& sender, DependencyPropertyChangedEventArgs const&)
    {
        if (auto card = sender.try_as<AltTabPlus_UI::SettingCard>())
            get_self<SettingCard>(card)->Update();
    }

    void SettingCard::Update()
    {
        if (!m_loaded)
            return;
        const auto show = [](const hstring& text)
        { return text.empty() ? Visibility::Collapsed : Visibility::Visible; };
        DescriptionText().Visibility(show(Description()));
        NoteText().Visibility(show(Note()));
        BadgeView().Visibility(show(Badge()));
        // Side by side only with a badge: a row doesn't wrap its text.
        HeaderRow().Orientation(Badge().empty() ? Controls::Orientation::Vertical : Controls::Orientation::Horizontal);
        // A card inside an open one has no icon: its text lines up under the header's text.
        IconView().Visibility(IsNested() ? Visibility::Collapsed : show(Glyph()));
        if (IsNested())
        {
            Card().Style(::AltTabPlus::UI::AppStyle(L"SettingsNestedCardStyle"));
            Tint().Margin(Thickness{-58, -8, -60, -8});
            Tint().CornerRadius({});
        }
        const std::wstring name(Header());
        if (auto action = Action().try_as<UIElement>())
            ::AltTabPlus::UI::NameControls(action, name, std::wstring(Description()));
        Automation::AutomationProperties::SetName(
            ResetLink(), ::AltTabPlus::Common::Localization::Format(
                             ::AltTabPlus::Common::Tr("settings.resetNamed", L"Reset {0}"), {name}));
        const auto items = Items().try_as<Windows::Foundation::Collections::IVector<IInspectable>>();
        if (items && items.Size() > 0)
            BecomeExpander();
        if (m_expander && m_expander.IsExpanded() != IsExpanded())
            m_expander.IsExpanded(IsExpanded());
    }

    void SettingCard::BecomeExpander()
    {
        if (m_expander)
        {
            m_expander.Content().as<Controls::ItemsControl>().ItemsSource(Items());
            return;
        }
        m_expander = FindName(L"ExpanderHost").as<Controls::Expander>();
        auto card  = Card();
        uint32_t index{};
        if (Root().Children().IndexOf(card, index))
            Root().Children().RemoveAt(index);
        // The expander draws the fill, outline and corners; the card is only its header row.
        card.Style(::AltTabPlus::UI::AppStyle(L"SettingsExpanderHeaderCardStyle"));
        Tint().Margin(Thickness{-16, -16, -48, -16});
        m_expander.Header(card);
        auto list = m_expander.Content().as<Controls::ItemsControl>();
        list.ItemTemplateSelector(FindTemplates());
        list.ItemsSource(Items());
        m_expander.IsExpanded(IsExpanded());
        m_expander.Expanding(
            [weak = get_weak()](auto&&, auto&&)
            {
                if (auto self = weak.get())
                    self->IsExpanded(true);
            });
        m_expander.Collapsed(
            [weak = get_weak()](auto&&, auto&&)
            {
                if (auto self = weak.get())
                    self->IsExpanded(false);
            });
        m_expander.Loaded(
            [weak = get_weak()](auto&&, auto&&)
            {
                if (auto self = weak.get())
                    ::AltTabPlus::UI::NameExpanderHeader(self->m_expander, std::wstring(self->Header()),
                                                         std::wstring(self->Description()));
            });
    }

    Controls::DataTemplateSelector SettingCard::FindTemplates() const
    {
        const auto key = box_value(L"SettingTemplates");
        for (DependencyObject node = *this; node; node = Media::VisualTreeHelper::GetParent(node))
        {
            if (auto element = node.try_as<FrameworkElement>(); element && element.Resources().HasKey(key))
                return element.Resources().Lookup(key).as<Controls::DataTemplateSelector>();
        }
        return nullptr;
    }

    void SettingCard::Flash()
    {
        auto storyboard = Resources().Lookup(box_value(L"FlashStoryboard")).as<Media::Animation::Storyboard>();
        storyboard.Stop();
        storyboard.Begin();
    }

    event_token SettingCard::ResetClick(
        Windows::Foundation::TypedEventHandler<AltTabPlus_UI::SettingCard, IInspectable> const& handler)
    {
        return m_resetClick.add(handler);
    }
    void SettingCard::ResetClick(event_token const& token) noexcept
    {
        m_resetClick.remove(token);
    }

    void SettingCard::OnResetClick(IInspectable const&, RoutedEventArgs const&)
    {
        m_resetClick(*this, nullptr);
    }
}
