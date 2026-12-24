#include "pch.h"

#include "SettingsUi.h"

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/DocumentEditor.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace AltTabPlus::UI
{
    Style AppStyle(const wchar_t* key)
    {
        return Application::Current().Resources().Lookup(box_value(key)).as<Style>();
    }

    TextBlock StyledText(const std::wstring& text, const wchar_t* style)
    {
        TextBlock block;
        block.Style(AppStyle(style));
        block.Text(text);
        block.TextWrapping(TextWrapping::Wrap);
        return block;
    }

    void NameExpanderHeader(const Expander& expander, const std::wstring& name, const std::wstring& help)
    {
        // UI Automation shows the expander itself as the button; keyboard focus is on the one inside.
        Automation::AutomationProperties::SetName(expander, name);
        Automation::AutomationProperties::SetHelpText(expander, help);
        // Not UpdateLayout: it lays out the whole window, once for every expander on a page.
        expander.ApplyTemplate();
        std::vector<DependencyObject> pending{expander};
        while (!pending.empty())
        {
            const auto node = pending.back();
            pending.pop_back();
            if (const auto button = node.try_as<Primitives::ToggleButton>())
            {
                Automation::AutomationProperties::SetName(button, name);
                Automation::AutomationProperties::SetHelpText(button, help);
                return;
            }
            const int count = Media::VisualTreeHelper::GetChildrenCount(node);
            for (int i = count - 1; i >= 0; --i)
                pending.push_back(Media::VisualTreeHelper::GetChild(node, i));
        }
    }

    namespace
    {
        std::vector<std::weak_ptr<GradualList>> g_lists; // UI thread only
    }

    GradualList::GradualList(const ItemsControl& target, std::vector<IInspectable> items, std::size_t first)
        : m_shown(single_threaded_observable_vector<IInspectable>()), m_items(std::move(items))
    {
        Add(first);
        target.ItemsSource(m_shown);
    }

    std::shared_ptr<GradualList> GradualList::Show(const ItemsControl& target, std::vector<IInspectable> items,
                                                   std::size_t first)
    {
        const auto list = std::make_shared<GradualList>(target, std::move(items), first);
        std::erase_if(g_lists, [](const std::weak_ptr<GradualList>& old) { return old.expired(); });
        g_lists.push_back(list);
        Continue(list);
        return list;
    }

    void GradualList::Finish()
    {
        Add(m_items.size());
    }

    void GradualList::FinishAll()
    {
        for (const auto& list : g_lists)
        {
            if (const auto self = list.lock())
                self->Finish();
        }
    }

    void GradualList::Add(std::size_t count)
    {
        for (; count > 0 && m_next < m_items.size(); --count)
            m_shown.Append(m_items[m_next++]);
    }

    // Behind input and drawing, a few at a time. Stops by itself once nobody holds the list.
    void GradualList::Continue(const std::weak_ptr<GradualList>& list)
    {
        const auto now = list.lock();
        if (!now || now->m_next >= now->m_items.size())
            return;
        Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue(
            Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
            [list]
            {
                if (const auto self = list.lock())
                {
                    self->Add(kStep);
                    Continue(list);
                }
            });
    }

    void NameControls(const UIElement& element, const std::wstring& name, const std::wstring& help, int depth)
    {
        if (!element || depth > 3 || name.empty())
            return;
        if (auto control = element.try_as<Control>())
        {
            auto peer = Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(control);
            if (peer && peer.GetName().empty())
                Automation::AutomationProperties::SetName(control, name);
            if (!help.empty() && Automation::AutomationProperties::GetHelpText(control).empty())
                Automation::AutomationProperties::SetHelpText(control, help);
            return;
        }
        if (auto panel = element.try_as<Panel>())
        {
            for (const auto& child : panel.Children())
                NameControls(child, name, help, depth + 1);
        }
    }

    Media::ImageSource IconBitmap(const WindowModel::IconImage& image)
    {
        if (image.Empty())
            return nullptr;
        Media::Imaging::WriteableBitmap bitmap(image.width, image.height);
        uint8_t* pixel = bitmap.PixelBuffer().data();
        for (const std::uint32_t argb : image.pixels)
        {
            // Straight BGRA in, premultiplied BGRA out.
            const std::uint32_t a = argb >> 24;
            for (const int shift : {0, 8, 16})
                *pixel++ = static_cast<uint8_t>(((argb >> shift) & 0xFF) * a / 255);
            *pixel++ = static_cast<uint8_t>(a);
        }
        bitmap.Invalidate();
        return bitmap;
    }

    std::wstring PrettyName(const std::string& value)
    {
        return Common::Tr("name." + value, Common::ToUtf16(Customization::PlainName(value)));
    }

    void ApplyLanguage(const winrt::Microsoft::UI::Xaml::FrameworkElement& root)
    {
        const std::string tag = XamlLanguage();
        if (!tag.empty())
            root.Language(winrt::hstring(Common::ToUtf16(tag)));
    }

    std::string XamlLanguage()
    {
        const std::string& tag = Common::Localization::Language();
        if (tag == Common::Localization::kPseudoLocale)
            return {};
        return tag == "zh-Hans" ? "zh-CN" : tag; // WinUI's own texts are filed by region
    }
}
