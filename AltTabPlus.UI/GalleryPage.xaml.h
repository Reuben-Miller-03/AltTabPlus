#pragma once

#include "GalleryPage.g.h"

#include <vector>

#include "AltTabPlus.Customization/Gallery.h"
#include "GalleryItem.h"
#include "Loc.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See GalleryPage.idl and GalleryPage.xaml. Network and file work runs on the thread pool
    // (Engine/GalleryClient.h); results come back to the UI thread. A newer load makes older
    // ones stop at their next step (m_generation).
    struct GalleryPage : GalleryPageT<GalleryPage>
    {
        GalleryPage() = default;

        void Attach(::AltTabPlus::UI::SettingsHost& host) { m_host = &host; }
        // Reads the index (and then the previews) again; finishes when the list is shown.
        Windows::Foundation::IAsyncAction LoadAsync();

        void OnRefresh(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSearchChanged(Windows::Foundation::IInspectable const&,
                             Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
        fire_and_forget OnAction(Windows::Foundation::IInspectable const& sender,
                                 Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        fire_and_forget LoadPreviews(int generation);
        void ShowMatches();
        void UpdateStates();
        static std::wstring StatusText(const ::AltTabPlus::Customization::GalleryStatus& status);

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
        int m_generation                       = 0;
        ::AltTabPlus::Customization::GalleryLocation m_location;
        std::vector<::AltTabPlus::Customization::GalleryEntry> m_entries;
        std::vector<com_ptr<GalleryItem>> m_items; // parallel to m_entries
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct GalleryPage : GalleryPageT<GalleryPage, implementation::GalleryPage>
    {
    };
}
