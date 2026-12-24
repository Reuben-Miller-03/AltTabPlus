#include "pch.h"

#include "GalleryItem.h"
#if __has_include("GalleryItem.g.cpp")
#include "GalleryItem.g.cpp"
#endif

namespace winrt::AltTabPlus_UI::implementation
{
    void GalleryItem::Raise(std::wstring_view name)
    {
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs(hstring(name)));
    }

    void GalleryItem::SetPreview(Microsoft::UI::Xaml::Media::ImageSource const& preview)
    {
        m_preview = preview;
        Raise(L"Preview");
        Raise(L"PreviewPlaceholder");
    }

    void GalleryItem::SetState(std::wstring status, std::wstring action, std::wstring actionName)
    {
        m_fields.status     = std::move(status);
        m_fields.action     = std::move(action);
        m_fields.actionName = std::move(actionName);
        for (const auto* name : {L"Status", L"Action", L"ActionName", L"HasAction"})
            Raise(name);
    }
}
