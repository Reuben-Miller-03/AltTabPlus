#pragma once

#include "ListEntry.g.h"

#include <string>

namespace winrt::AltTabPlus_UI::implementation
{
    // See ListEntry.idl. Made in C++ with MakeListEntry, never from XAML.
    struct ListEntry : ListEntryT<ListEntry>
    {
        struct Fields
        {
            std::wstring id;
            std::wstring title;
            std::wstring detail;
            std::wstring action;
            std::wstring actionName;
            std::wstring secondAction;
            std::wstring secondActionName;
        };

        explicit ListEntry(Fields fields) : m_fields(std::move(fields)) {}

        hstring Id() const { return hstring(m_fields.id); }
        hstring Title() const { return hstring(m_fields.title); }
        hstring Detail() const { return hstring(m_fields.detail); }
        hstring Action() const { return hstring(m_fields.action); }
        hstring ActionName() const { return hstring(m_fields.actionName); }
        hstring SecondAction() const { return hstring(m_fields.secondAction); }
        hstring SecondActionName() const { return hstring(m_fields.secondActionName); }
        bool HasAction() const noexcept { return !m_fields.action.empty(); }
        bool HasSecondAction() const noexcept { return !m_fields.secondAction.empty(); }

    private:
        Fields m_fields;
    };
}

namespace AltTabPlus::UI
{
    inline winrt::AltTabPlus_UI::ListEntry MakeListEntry(winrt::AltTabPlus_UI::implementation::ListEntry::Fields fields)
    {
        return winrt::make<winrt::AltTabPlus_UI::implementation::ListEntry>(std::move(fields));
    }

    // The entries as an ItemsSource.
    inline winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable>
    NewEntryList()
    {
        return winrt::single_threaded_observable_vector<winrt::Windows::Foundation::IInspectable>();
    }
}
