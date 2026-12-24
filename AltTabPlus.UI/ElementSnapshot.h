#pragma once

#include <string>
#include <vector>

namespace AltTabPlus::UI
{
    // Saves what a XAML element shows as a PNG (RenderTargetBitmap). UI thread. Mica and Acrylic
    // aren't part of the XAML tree, so they don't appear.
    winrt::Windows::Foundation::IAsyncOperation<bool> SaveElementPngAsync(winrt::Microsoft::UI::Xaml::UIElement element,
                                                                          std::wstring path);

    // Every interactive control under `root` whose UI Automation name is empty, described as
    // "ComboBox (row 3)" (every control has a name). Uses the controls'
    // own automation peers, so it sees what Narrator would read.
    std::vector<std::wstring> UnnamedControls(winrt::Microsoft::UI::Xaml::DependencyObject const& root);
}
