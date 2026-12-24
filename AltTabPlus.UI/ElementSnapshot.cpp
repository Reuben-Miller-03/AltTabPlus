#include "pch.h"

#include "ElementSnapshot.h"

#include <filesystem>
#include <fstream>

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace AltTabPlus::UI
{
    Windows::Foundation::IAsyncOperation<bool> SaveElementPngAsync(UIElement element, std::wstring path)
    {
        try
        {
            Media::Imaging::RenderTargetBitmap target;
            co_await target.RenderAsync(element);
            auto pixels = co_await target.GetPixelsAsync();
            if (target.PixelWidth() <= 0 || target.PixelHeight() <= 0)
                co_return false;
            Windows::Storage::Streams::InMemoryRandomAccessStream stream;
            auto encoder = co_await Windows::Graphics::Imaging::BitmapEncoder::CreateAsync(
                Windows::Graphics::Imaging::BitmapEncoder::PngEncoderId(), stream);
            encoder.SetPixelData(Windows::Graphics::Imaging::BitmapPixelFormat::Bgra8,
                                 Windows::Graphics::Imaging::BitmapAlphaMode::Premultiplied,
                                 static_cast<uint32_t>(target.PixelWidth()),
                                 static_cast<uint32_t>(target.PixelHeight()), 96.0, 96.0,
                                 array_view<uint8_t const>(pixels.data(), pixels.Length()));
            co_await encoder.FlushAsync();
            const auto size = static_cast<uint32_t>(stream.Size());
            Windows::Storage::Streams::DataReader reader(stream.GetInputStreamAt(0));
            co_await reader.LoadAsync(size);
            std::vector<uint8_t> bytes(size);
            reader.ReadBytes(bytes);
            std::ofstream file(std::filesystem::path(path), std::ios::binary);
            file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            co_return file.good();
        }
        catch (...)
        {
            co_return false;
        }
    }

    namespace
    {
        void Walk(DependencyObject const& node, std::vector<std::wstring>& unnamed, int& index)
        {
            const int count = Media::VisualTreeHelper::GetChildrenCount(node);
            for (int i = 0; i < count; ++i)
            {
                auto child = Media::VisualTreeHelper::GetChild(node, i);
                // Nothing in a collapsed part can be reached (e.g. More options on a page without any).
                if (const auto element = child.try_as<UIElement>();
                    element && element.Visibility() == Visibility::Collapsed)
                    continue;
                // Interactive controls only: the things a keyboard or Narrator user lands on.
                auto control = child.try_as<Controls::Control>();
                // An Expander isn't a tab stop, but it's what UI Automation shows as the button.
                if (control && (control.IsTabStop() || control.try_as<Controls::Expander>()) &&
                    control.Visibility() == Visibility::Visible)
                {
                    ++index;
                    if (auto peer = Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(control))
                    {
                        if (peer.IsControlElement() && peer.GetName().empty())
                        {
                            // The x:Name or AutomationId, when there is one, says which control it is.
                            std::wstring id(control.Name());
                            if (id.empty())
                                id = peer.GetAutomationId();
                            unnamed.push_back(std::wstring(get_class_name(control)) + L" (#" + std::to_wstring(index) +
                                              (id.empty() ? L"" : L", " + id) + L")");
                        }
                    }
                    // A control's own template (e.g. a ComboBox's parts) belongs to it.
                    if (control.try_as<Controls::ComboBox>() || control.try_as<Controls::TextBox>() ||
                        control.try_as<Controls::Slider>() || control.try_as<Controls::ToggleSwitch>() ||
                        control.try_as<Controls::NumberBox>() || control.try_as<Controls::AutoSuggestBox>())
                    {
                        continue;
                    }
                }
                Walk(child, unnamed, index);
            }
        }
    }

    std::vector<std::wstring> UnnamedControls(DependencyObject const& root)
    {
        std::vector<std::wstring> unnamed;
        int index = 0;
        Walk(root, unnamed, index);
        return unnamed;
    }
}
