#include "PeekWindow.h"

#include "AltTabPlus.Common/Log.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace AltTabPlus::Thumbnails
{
    namespace
    {
        constexpr wchar_t kClassName[] = L"AltTabPlus.Peek";
    }

    PeekWindow::PeekWindow(IDwmThumbnailApi& api, std::function<void()> onClick)
        : m_api(api), m_onClick(std::move(onClick))
    {
    }

    PeekWindow::~PeekWindow()
    {
        m_thumbnails.reset();
        if (m_window)
            DestroyWindow(m_window);
    }

    LRESULT CALLBACK PeekWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<PeekWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (message)
        {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_LBUTTONUP:
            if (self && self->m_onClick)
                self->m_onClick();
            return 0;
        default: return DefWindowProcW(hwnd, message, wParam, lParam);
        }
    }

    bool PeekWindow::Create()
    {
        if (m_window)
            return true;
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW type{sizeof(type)};
        type.lpfnWndProc   = &PeekWindow::WindowProc;
        type.hInstance     = instance;
        type.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
        type.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        type.lpszClassName = kClassName;
        RegisterClassExW(&type); // fails harmlessly when it's already registered
        m_window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClassName, L"", WS_POPUP, 0, 0,
                                   0, 0, nullptr, nullptr, instance, nullptr);
        if (!m_window)
        {
            ATP_LOG_WARN("Peek: couldn't create the window (error {})", GetLastError());
            return false;
        }
        SetWindowLongPtrW(m_window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        // Glass everywhere: where the peeked window is see-through, so is the peek.
        const MARGINS all{-1, -1, -1, -1};
        DwmExtendFrameIntoClientArea(m_window, &all);
        m_thumbnails = std::make_unique<ThumbnailManager>(m_api, m_window);
        return true;
    }

    bool PeekWindow::Show(HWND target, HWND overlay)
    {
        // A thumbnail covers the visible frame, without the invisible resize borders that
        // GetWindowRect counts (measured on Windows 11 25H2, also for maximised windows).
        RECT frame{};
        if (!target || IsIconic(target) ||
            FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) ||
            IsRectEmpty(&frame) || !Create())
        {
            Hide();
            return false;
        }
        const int width  = frame.right - frame.left;
        const int height = frame.bottom - frame.top;
        const DWORD corner =
            IsZoomed(target) ? static_cast<DWORD>(DWMWCP_DONOTROUND) : static_cast<DWORD>(DWMWCP_ROUND);
        DwmSetWindowAttribute(m_window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        const PixelRect area{0, 0, width, height};
        const ThumbnailRequest request{target, 0, area, area};
        SetWindowPos(m_window, overlay ? overlay : HWND_TOPMOST, frame.left, frame.top, width, height,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        m_thumbnails->Update({&request, 1}, 1);
        if (!m_thumbnails->IsLive(target))
        {
            Hide();
            return false;
        }
        m_target = target;
        ShowWindow(m_window, SW_SHOWNOACTIVATE);
        return true;
    }

    void PeekWindow::Hide()
    {
        m_target = nullptr;
        if (!m_window)
            return;
        ShowWindow(m_window, SW_HIDE);
        m_thumbnails->Clear();
    }
}
