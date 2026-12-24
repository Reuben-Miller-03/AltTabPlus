// A small window with a real tab control, for the TabsIntegration tests:
// `TabFixture.exe [tab count]` shows "Tab 1" … "Tab N" with the first selected, until
// it's closed. The tests read and select its tabs through UI Automation like any other app's.
#include <Windows.h>
#include <CommCtrl.h>

#include <algorithm>
#include <cwchar>
#include <string>

#pragma comment(lib, "comctl32.lib")

namespace
{
    constexpr wchar_t kClassName[] = L"AltTabPlusTabFixture";
    HWND g_tabs                    = nullptr;

    LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_SIZE:
            if (g_tabs)
                MoveWindow(g_tabs, 0, 0, LOWORD(lParam), HIWORD(lParam), TRUE);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default:         return DefWindowProcW(hwnd, message, wParam, lParam);
        }
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int)
{
    const int count = std::max(1, static_cast<int>(std::wcstol(commandLine, nullptr, 10)));

    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_TAB_CLASSES};
    InitCommonControlsEx(&controls);

    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc   = WindowProc;
    windowClass.hInstance     = instance;
    windowClass.lpszClassName = kClassName;
    windowClass.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&windowClass);

    HWND window = CreateWindowExW(0, kClassName, L"AltTabPlus TabFixture", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                  CW_USEDEFAULT, 640, 200, nullptr, nullptr, instance, nullptr);
    g_tabs = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 640, 200, window,
                             nullptr, instance, nullptr);
    for (int i = 0; i < count; ++i)
    {
        std::wstring text = L"Tab " + std::to_wstring(i + 1);
        TCITEMW item{};
        item.mask    = TCIF_TEXT;
        item.pszText = text.data();
        SendMessageW(g_tabs, TCM_INSERTITEMW, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&item));
    }
    ShowWindow(window, SW_SHOWNOACTIVATE);

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
