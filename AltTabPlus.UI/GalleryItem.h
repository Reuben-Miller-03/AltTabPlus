#pragma once

#include "GalleryItem.g.h"

#include <string>

namespace winrt::AltTabPlus_UI::implementation
{
    // See GalleryItem.idl.
    struct GalleryItem : GalleryItemT<GalleryItem>
    {
        struct Fields
        {
            std::wstring id, name, byline, description, tags, status, action, actionName;
        };

        explicit GalleryItem(Fields fields) : m_fields(std::move(fields)) {}

        hstring Id() const { return hstring(m_fields.id); }
        hstring Name() const { return hstring(m_fields.name); }
        hstring Byline() const { return hstring(m_fields.byline); }
        hstring Description() const { return hstring(m_fields.description); }
        hstring Tags() const { return hstring(m_fields.tags); }
        hstring Status() const { return hstring(m_fields.status); }
        hstring Action() const { return hstring(m_fields.action); }
        hstring ActionName() const { return hstring(m_fields.actionName); }
        bool HasAction() const noexcept { return !m_fields.action.empty(); }
        Microsoft::UI::Xaml::Media::ImageSource Preview() const { return m_preview; }
        Microsoft::UI::Xaml::Visibility PreviewPlaceholder() const
        {
            return m_preview ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
        }

        // Not in the IDL: the page changes these.
        void SetPreview(Microsoft::UI::Xaml::Media::ImageSource const& preview);
        // After an install: the new status and button.
        void SetState(std::wstring status, std::wstring action, std::wstring actionName);

        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)
        {
            return m_propertyChanged.add(handler);
        }
        void PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }

    private:
        void Raise(std::wstring_view name);

        Fields m_fields;
        Microsoft::UI::Xaml::Media::ImageSource m_preview{nullptr};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}
