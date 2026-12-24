#pragma once

#include <optional>

namespace AltTabPlus::UI
{
    // The theme editor's eyedropper: freezes the screen (one capture of every monitor), shows
    // it full-screen with a cross-hair, and returns the colour of the pixel the user clicks.
    // Esc or a right-click cancels. Modal; UI thread only. Only our own capture is shown and
    // read; no other window is touched.
    std::optional<COLORREF> PickScreenColor(HWND owner);
}
