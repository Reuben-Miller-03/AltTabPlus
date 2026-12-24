#include "pch.h"

#include "ScreenColorPicker.h"

#include <windowsx.h>

#include "AltTabPlus.Common/Localization.h"

namespace AltTabPlus::UI
{
    namespace
    {
        constexpr const wchar_t* kClass = L"AltTabPlus.ScreenColorPicker";

        struct PickerState
        {
            HDC memory     = nullptr; // the frozen screen
            HBITMAP bitmap = nullptr;
            HGDIOBJ old    = nullptr;
            int left = 0, top = 0, width = 0, height = 0;
            std::optional<COLORREF> result;
            bool done = false;
        };

        LRESULT CALLBACK PickerProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
        {
            auto* state = reinterpret_cast<PickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            switch (message)
            {
            case WM_NCCREATE:
                SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                                  reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
                return DefWindowProcW(hwnd, message, wParam, lParam);
            case WM_PAINT:
            {
                PAINTSTRUCT paint;
                HDC dc = BeginPaint(hwnd, &paint);
                if (state)
                    BitBlt(dc, 0, 0, state->width, state->height, state->memory, 0, 0, SRCCOPY);
                EndPaint(hwnd, &paint);
                return 0;
            }
            case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_CROSS)); return TRUE;
            case WM_LBUTTONDOWN:
                if (state)
                {
                    const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
                    state->result = GetPixel(state->memory, x, y);
                    state->done   = true;
                }
                return 0;
            case WM_RBUTTONDOWN:
            case WM_KILLFOCUS:
                if (state)
                    state->done = true;
                return 0;
            case WM_KEYDOWN:
                if (wParam == VK_ESCAPE && state)
                    state->done = true;
                return 0;
            default: return DefWindowProcW(hwnd, message, wParam, lParam);
            }
        }
    }

    std::optional<COLORREF> PickScreenColor(HWND owner)
    {
        PickerState state;
        state.left   = GetSystemMetrics(SM_XVIRTUALSCREEN);
        state.top    = GetSystemMetrics(SM_YVIRTUALSCREEN);
        state.width  = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        state.height = GetSystemMetrics(SM_CYVIRTUALSCREEN);

        // Capture first, with our own windows out of the way.
        if (owner)
            ShowWindow(owner, SW_HIDE);
        Sleep(150); // let DWM draw without them
        HDC screen   = GetDC(nullptr);
        state.memory = CreateCompatibleDC(screen);
        state.bitmap = CreateCompatibleBitmap(screen, state.width, state.height);
        state.old    = SelectObject(state.memory, state.bitmap);
        BitBlt(state.memory, 0, 0, state.width, state.height, screen, state.left, state.top, SRCCOPY | CAPTUREBLT);
        ReleaseDC(nullptr, screen);

        WNDCLASSEXW windowClass{sizeof(windowClass)};
        windowClass.lpfnWndProc   = &PickerProc;
        windowClass.hInstance     = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = kClass;
        RegisterClassExW(&windowClass);
        HWND picker = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass,
                                      ::AltTabPlus::Common::Tr("designer.pickColour", L"Pick a colour").c_str(),
                                      WS_POPUP, state.left, state.top, state.width, state.height, nullptr, nullptr,
                                      GetModuleHandleW(nullptr), &state);
        if (picker)
        {
            ShowWindow(picker, SW_SHOW);
            SetForegroundWindow(picker);
            MSG message;
            while (!state.done)
            {
                const BOOL got = GetMessageW(&message, nullptr, 0, 0);
                if (got <= 0)
                {
                    if (got == 0)
                        PostQuitMessage(static_cast<int>(message.wParam)); // leave WM_QUIT for the app
                    break;
                }
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            DestroyWindow(picker);
        }

        SelectObject(state.memory, state.old);
        DeleteObject(state.bitmap);
        DeleteDC(state.memory);
        if (owner)
        {
            ShowWindow(owner, SW_SHOW);
            SetForegroundWindow(owner);
        }
        return state.result;
    }
}
