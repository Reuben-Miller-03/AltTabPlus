#pragma once

#include <Windows.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace AltTabPlus::WindowModel
{
    // Windows in most-recently-used order (index 0 = most recent). Small enough that a vector
    // beats anything cleverer.
    class MruList
    {
    public:
        // Moves (or adds) a window to the front.
        void Touch(HWND hwnd)
        {
            Remove(hwnd);
            m_order.insert(m_order.begin(), hwnd);
        }

        // Adds a window that appeared without being activated, just behind the most recent
        // one (where Windows' own z-order puts it). No-op if already present.
        void AddBehindFront(HWND hwnd)
        {
            if (Contains(hwnd))
            {
                return;
            }
            m_order.insert(m_order.begin() + std::min<std::size_t>(1, m_order.size()), hwnd);
        }

        // Adds at the back (used when seeding from z-order). No-op if already present.
        void AddBack(HWND hwnd)
        {
            if (!Contains(hwnd))
            {
                m_order.push_back(hwnd);
            }
        }

        void Remove(HWND hwnd) { m_order.erase(std::remove(m_order.begin(), m_order.end(), hwnd), m_order.end()); }

        bool Contains(HWND hwnd) const { return std::find(m_order.begin(), m_order.end(), hwnd) != m_order.end(); }
        const std::vector<HWND>& Order() const noexcept { return m_order; }
        std::size_t Size() const noexcept { return m_order.size(); }
        void Clear() noexcept { m_order.clear(); }

    private:
        std::vector<HWND> m_order;
    };
}
