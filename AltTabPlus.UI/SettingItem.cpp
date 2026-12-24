#include "pch.h"

#include "SettingItem.h"
#if __has_include("SettingItem.g.cpp")
#include "SettingItem.g.cpp"
#endif
#if __has_include("SettingTemplateSelector.g.cpp")
#include "SettingTemplateSelector.g.cpp"
#endif

#include <cmath>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using Json = ::AltTabPlus::Settings::Json;
using Windows::Foundation::IInspectable;

namespace winrt::AltTabPlus_UI::implementation
{
    SettingItem::SettingItem(Options options)
        : m_options(std::move(options)), m_choices(single_threaded_observable_vector<IInspectable>())
    {
        for (const auto& label : m_options.labels)
            m_choices.Append(box_value(label));
        m_status = m_options.status;
    }

    bool SettingItem::IsFor(std::string_view key) const
    {
        return m_options.key == key ||
               std::find(m_options.keys.begin(), m_options.keys.end(), key) != m_options.keys.end();
    }

    // What to know about the setting once it's on ("Windows uses these swipes too…") would only be
    // noise before.
    hstring SettingItem::Note() const
    {
        std::wstring note = m_options.note;
        if (m_modified && !m_options.changedNote.empty())
            note += (note.empty() ? L"" : L" ") + m_options.changedNote;
        return hstring(note);
    }

    void SettingItem::SetStatus(std::wstring_view status)
    {
        if (m_status == status)
            return;
        m_status = status;
        Raise(L"Status");
    }

    void SettingItem::SetCanPress(bool value)
    {
        m_canPress = value;
        Raise(L"CanPress");
    }

    void SettingItem::SetDescription(std::wstring description)
    {
        m_options.description = std::move(description);
        Raise(L"Description");
    }

    hstring SettingItem::Key() const
    {
        return hstring(ToUtf16(m_options.key));
    }

    void SettingItem::Load(const Json& value)
    {
        m_loading        = true;
        const auto& kind = m_options.kind;
        if ((kind == L"toggle" || kind == L"tick") && value.is_boolean())
        {
            m_isOn = value.get<bool>();
            Raise(L"IsOn");
            Raise(L"StateText");
            Raise(L"IsTicked");
        }
        else if (kind == L"percent" && value.is_number())
        {
            m_number = std::round(value.get<double>() * 100);
            Raise(L"Number");
            Raise(L"NumberText");
        }
        else if (kind == L"duration" && value.is_number())
        {
            LoadDuration(value.get<int>());
        }
        else if (kind == L"number" && value.is_number())
        {
            m_number = value.get<double>();
            Raise(L"Number");
        }
        else if (kind == L"choice" && value.is_string())
        {
            const auto found = std::find(m_options.values.begin(), m_options.values.end(), value.get<std::string>());
            m_selectedIndex =
                found == m_options.values.end() ? -1 : static_cast<int32_t>(found - m_options.values.begin());
            Raise(L"SelectedIndex");
        }
        else if (kind == L"text" && value.is_string())
        {
            m_text = hstring(ToUtf16(value.get<std::string>()));
            Raise(L"Text");
        }
        else if (kind == L"list" && value.is_array())
        {
            std::wstring lines;
            for (const auto& item : value)
            {
                if (item.is_string())
                    lines += (lines.empty() ? L"" : L"\r") + ToUtf16(item.get<std::string>());
            }
            m_text = hstring(lines);
            Raise(L"Text");
        }
        m_loading = false;
    }

    void SettingItem::SetModified(bool modified)
    {
        if (modified == m_modified)
            return;
        m_modified = modified;
        Raise(L"IsModified");
        if (!m_options.changedNote.empty())
            Raise(L"Note");
    }

    // One of the named amounts, or Custom with its number.
    void SettingItem::LoadDuration(int amount)
    {
        m_number         = amount;
        const auto found = std::find(m_options.amounts.begin(), m_options.amounts.end(), amount);
        m_selectedIndex  = static_cast<int32_t>(found - m_options.amounts.begin()); // the end is Custom
        Raise(L"SelectedIndex");
        Raise(L"IsCustom");
        Raise(L"Seconds");
    }

    void SettingItem::Seconds(double value)
    {
        if (std::isnan(value) || !IsCustom())
            return;
        const double amount =
            std::clamp(std::round(value * m_options.unitsPerSecond), m_options.minimum, m_options.maximum);
        if (amount == m_number)
            return;
        m_number = amount;
        Raise(L"Seconds");
        Report(static_cast<std::int64_t>(amount));
    }

    hstring SettingItem::NumberText() const
    {
        return hstring(::AltTabPlus::Common::Localization::Format(Tr("settings.percent", L"{0}%"),
                                                                  {std::to_wstring(std::lround(m_number))}));
    }

    void SettingItem::AddChild(SettingItem& child)
    {
        if (!m_children)
            m_children = single_threaded_observable_vector<IInspectable>();
        m_children.Append(child.get_strong().as<AltTabPlus_UI::SettingItem>());
    }

    void SettingItem::IsExpanded(bool value)
    {
        if (value == m_expanded)
            return;
        m_expanded = value;
        Raise(L"IsExpanded");
    }

    void SettingItem::SetAvailable(bool available)
    {
        if (available == m_available)
            return;
        m_available = available;
        Raise(L"IsAvailable");
    }

    void SettingItem::IsOn(bool value)
    {
        if (value == m_isOn)
            return;
        m_isOn = value;
        Raise(L"IsOn");
        Raise(L"StateText");
        Raise(L"IsTicked");
        Report(value);
    }

    hstring SettingItem::StateText() const
    {
        return hstring(m_isOn ? Tr("switch.on", L"On") : Tr("switch.off", L"Off"));
    }

    void SettingItem::Number(double value)
    {
        if (std::isnan(value) || value == m_number)
            return;
        m_number = value;
        Raise(L"Number");
        Raise(L"NumberText");
        if (m_options.kind == L"percent")
            Report(std::clamp(value / 100, m_options.minimum / 100, m_options.maximum / 100));
        else if (m_options.integer)
            Report(static_cast<std::int64_t>(std::llround(value)));
        else
            Report(value);
    }

    void SettingItem::SelectedIndex(int32_t value)
    {
        if (value == m_selectedIndex)
            return;
        m_selectedIndex = value;
        Raise(L"SelectedIndex");
        if (m_options.kind == L"duration")
        {
            Raise(L"IsCustom");
            Raise(L"Seconds");
            // Custom starts from the amount there was.
            if (value >= 0 && static_cast<std::size_t>(value) < m_options.amounts.size())
            {
                m_number = m_options.amounts[static_cast<std::size_t>(value)];
                Report(static_cast<std::int64_t>(m_options.amounts[static_cast<std::size_t>(value)]));
            }
            return;
        }
        if (value >= 0 && static_cast<std::size_t>(value) < m_options.values.size())
            Report(m_options.values[static_cast<std::size_t>(value)]);
    }

    void SettingItem::Text(hstring const& value)
    {
        if (value == m_text)
            return;
        m_text = value;
        Raise(L"Text");
        if (m_options.kind != L"list")
        {
            Report(ToUtf8(value));
            return;
        }
        // One entry per line; blank lines dropped.
        Json list = Json::array();
        const std::wstring all(value);
        std::size_t start = 0;
        while (start <= all.size())
        {
            auto end = all.find_first_of(L"\r\n", start);
            if (end == std::wstring::npos)
                end = all.size();
            if (end > start)
                list.push_back(ToUtf8(all.substr(start, end - start)));
            start = end + 1;
        }
        Report(std::move(list));
    }

    void SettingItem::Reset()
    {
        if (m_options.reset)
            m_options.reset(m_options.key);
    }

    void SettingItem::Report(Json value)
    {
        if (!m_loading && m_options.changed)
            m_options.changed(m_options.key, std::move(value));
    }

    void SettingItem::Raise(const wchar_t* property)
    {
        m_propertyChanged(*this, Data::PropertyChangedEventArgs{property});
    }

    event_token SettingItem::PropertyChanged(Data::PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }
    void SettingItem::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }

    DataTemplate SettingTemplateSelector::SelectTemplateCore(IInspectable const& item)
    {
        const auto setting = item.try_as<AltTabPlus_UI::SettingItem>();
        if (!setting)
            return nullptr;
        const auto kind = setting.Kind();
        if (kind == L"toggle")
            return m_toggle;
        if (kind == L"number")
            return m_number;
        if (kind == L"choice")
            return m_choice;
        if (kind == L"list")
            return m_list;
        if (kind == L"percent")
            return m_percent;
        if (kind == L"duration")
            return m_duration;
        if (kind == L"tick")
            return m_tick;
        if (kind == L"group")
            return m_group;
        if (kind == L"action")
            return m_action;
        if (kind == L"section")
            return m_section;
        if (kind == L"page")
            return m_page;
        return m_text;
    }

    DataTemplate SettingTemplateSelector::SelectTemplateCore(IInspectable const& item, DependencyObject const&)
    {
        return SelectTemplateCore(item);
    }
}
