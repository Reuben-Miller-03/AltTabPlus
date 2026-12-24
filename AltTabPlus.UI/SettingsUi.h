#pragma once

#include <memory>
#include <string>
#include <vector>

#include "AltTabPlus.WindowModel/Icons.h"

namespace AltTabPlus::UI
{
    // Small helpers for settings UI that is still built in code (editor lists, dialogs). They
    // use the styles in SettingsResources.xaml, so code-built parts look like the XAML ones.
    // UI thread only.

    // A style from the app's resources (SettingsResources.xaml or the WinUI type ramp).
    winrt::Microsoft::UI::Xaml::Style AppStyle(const wchar_t* key);

    // A wrapping TextBlock in one of those styles, e.g. L"SettingsSectionHeaderStyle".
    winrt::Microsoft::UI::Xaml::Controls::TextBlock StyledText(const std::wstring& text, const wchar_t* style);

    // Fills an ItemsControl so a long page appears at once: the first items straight away, the rest a
    // few at a time while nothing else is waiting. Hold it as long as the list is shown. UI thread only.
    class GradualList
    {
    public:
        using Item = winrt::Windows::Foundation::IInspectable;

        GradualList(const winrt::Microsoft::UI::Xaml::Controls::ItemsControl& target, std::vector<Item> items,
                    std::size_t first);
        static std::shared_ptr<GradualList> Show(const winrt::Microsoft::UI::Xaml::Controls::ItemsControl& target,
                                                 std::vector<Item> items, std::size_t first);
        void Finish();           // everything now (something on the page is looked for)
        static void FinishAll(); // every list being filled, also those inside a page's parts

    private:
        static constexpr std::size_t kStep = 3;
        void Add(std::size_t count);
        static void Continue(const std::weak_ptr<GradualList>& list);

        winrt::Windows::Foundation::Collections::IObservableVector<Item> m_shown{nullptr};
        std::vector<Item> m_items;
        std::size_t m_next = 0;
    };

    // Gives controls inside `element` that have no accessible name `name` (and `help`), so a
    // screen reader says "Check for updates, toggle switch" rather than just "toggle switch".
    void NameControls(const winrt::Microsoft::UI::Xaml::UIElement& element, const std::wstring& name,
                      const std::wstring& help, int depth = 0);

    // An Expander whose header is a panel gives its header button no name for Narrator; this
    // names (and describes) it. Call it once the expander's template is applied.
    void NameExpanderHeader(const winrt::Microsoft::UI::Xaml::Controls::Expander& expander, const std::wstring& name,
                            const std::wstring& help);

    // An app icon as an image. Null for an empty one.
    winrt::Microsoft::UI::Xaml::Media::ImageSource IconBitmap(const WindowModel::IconImage& image);

    // A JSON value or key as words: "onKey" → "On key", in the user's language.
    std::wstring PrettyName(const std::string& value);

    // Marks a window's content with the app's language: the right font for Chinese, Narrator's
    // voice. XamlLanguage is that language for WinUI ("" for the test language).
    void ApplyLanguage(const winrt::Microsoft::UI::Xaml::FrameworkElement& root);
    std::string XamlLanguage();
}
