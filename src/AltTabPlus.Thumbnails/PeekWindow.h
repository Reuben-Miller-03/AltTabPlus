#pragma once

#include <functional>
#include <memory>

#include "Thumbnails.h"

namespace AltTabPlus::Thumbnails
{
    // "Peek": the selected window at its real size and place on the desktop, under the switcher,
    // before it's activated. One borderless topmost window that never
    // takes focus, filled by a live DWM thumbnail; the peeked window itself isn't touched. UI
    // thread only.
    class PeekWindow
    {
    public:
        // onClick: the peeked window was clicked (the caller switches to it).
        PeekWindow(IDwmThumbnailApi& api, std::function<void()> onClick);
        ~PeekWindow();

        PeekWindow(const PeekWindow&)            = delete;
        PeekWindow& operator=(const PeekWindow&) = delete;

        // Shows `target` just below `overlay` in the z-order (or moves the peek to it). False,
        // and hidden, when there's nothing to show: a minimised or closed window has no picture.
        bool Show(HWND target, HWND overlay);
        void Hide();
        HWND Target() const noexcept { return m_target; } // null while hidden
        HWND Handle() const noexcept { return m_window; }

    private:
        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
        bool Create();

        IDwmThumbnailApi& m_api;
        std::function<void()> m_onClick;
        HWND m_window = nullptr;
        HWND m_target = nullptr;
        std::unique_ptr<ThumbnailManager> m_thumbnails;
    };
}
