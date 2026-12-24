#include "TabStore.h"

#include <algorithm>

namespace AltTabPlus::Integrations
{
    void TabStore::Update(HWND window, std::vector<TabInfo> tabs, bool justUsed, Clock::time_point now)
    {
        auto& entry = m_windows[window];
        std::vector<Tab> updated;
        updated.reserve(tabs.size());
        std::optional<std::wstring> previousSelected;
        for (const auto& old : entry.tabs)
        {
            if (old.info.selected)
                previousSelected = old.info.id;
        }
        for (auto& info : tabs)
        {
            Tab tab{window, std::move(info), 0};
            const auto old = std::find_if(entry.tabs.begin(), entry.tabs.end(),
                                          [&](const Tab& t) { return t.info.id == tab.info.id; });
            if (old != entry.tabs.end())
            {
                tab.lastUsed = old->lastUsed;
            }
            // The selected tab becomes the newest when the user was just in this window, or when
            // the selection changed since the last read (the user picked it at some point).
            if (tab.info.selected && (justUsed || (previousSelected && *previousSelected != tab.info.id)))
            {
                tab.lastUsed = ++m_clock;
            }
            updated.push_back(std::move(tab));
        }
        entry.tabs   = std::move(updated);
        entry.readAt = now;
    }

    void TabStore::Clear(HWND window, Clock::time_point now)
    {
        auto& entry = m_windows[window];
        entry.tabs.clear();
        entry.readAt = now;
    }

    void TabStore::Retain(const std::vector<HWND>& windows)
    {
        std::erase_if(m_windows, [&](const auto& item)
                      { return std::find(windows.begin(), windows.end(), item.first) == windows.end(); });
    }

    bool TabStore::Stale(HWND window, Clock::time_point now, std::chrono::seconds maxAge) const
    {
        const auto found = m_windows.find(window);
        return found == m_windows.end() || now - found->second.readAt > maxAge;
    }

    std::vector<TabStore::Tab> TabStore::OtherTabs(HWND window) const
    {
        std::vector<Tab> result;
        const auto found = m_windows.find(window);
        if (found == m_windows.end())
            return result;
        for (const auto& tab : found->second.tabs)
        {
            if (!tab.info.selected)
                result.push_back(tab);
        }
        std::stable_sort(result.begin(), result.end(),
                         [](const Tab& a, const Tab& b)
                         {
                             if ((a.lastUsed != 0) != (b.lastUsed != 0))
                                 return a.lastUsed != 0;
                             if (a.lastUsed != b.lastUsed)
                                 return a.lastUsed > b.lastUsed;
                             return a.info.index < b.info.index;
                         });
        return result;
    }

    std::vector<TabStore::Tab> TabStore::RecentTabs(const std::vector<HWND>& windows, std::size_t count) const
    {
        std::vector<Tab> result;
        for (HWND window : windows)
        {
            const auto found = m_windows.find(window);
            if (found == m_windows.end())
                continue;
            for (const auto& tab : found->second.tabs)
            {
                if (!tab.info.selected && tab.lastUsed != 0)
                    result.push_back(tab);
            }
        }
        std::sort(result.begin(), result.end(), [](const Tab& a, const Tab& b) { return a.lastUsed > b.lastUsed; });
        if (result.size() > count)
            result.resize(count);
        return result;
    }

    std::vector<TabStore::Tab> TabStore::AllTabs(HWND window) const
    {
        const auto found = m_windows.find(window);
        return found == m_windows.end() ? std::vector<Tab>{} : found->second.tabs;
    }
}
