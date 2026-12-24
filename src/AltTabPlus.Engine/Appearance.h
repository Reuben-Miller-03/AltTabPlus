#pragma once

#include <Windows.h>

#include <vector>

#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.WindowModel/Desktops.h"
#include "StateSnapshot.h"

namespace AltTabPlus::Engine
{
    // A window's width / height from its on-screen bounds, or 16:9 when it has no usable size
    // (e.g. minimised windows report a tiny off-screen rectangle).
    double WindowAspect(const RECT& bounds) noexcept;

    // What the layout engine needs to place the switcher's entries on one monitor. Physical
    // pixels in, DIPs out. Pure, so it's unit-tested.
    Customization::GeometryInput MakeGeometryInput(const std::vector<SwitcherEntry>& entries, int selected,
                                                   const RECT& workArea, UINT dpi, POINT cursor, bool searchVisible);

    // MonitorRule::Each: which entries go on which monitor's overlay, in that monitor's DIPs. The
    // main monitor's panel comes first and is always there; entries on no listed monitor
    // (palette entries, windows on a monitor that went away) go on it. Other monitors get a
    // panel only when they have entries, in the order given. Pure.
    std::vector<Customization::MonitorPanelInput> PlanMonitorPanels(
        const std::vector<SwitcherEntry>& entries, int selected, const std::vector<WindowModel::MonitorInfo>& monitors,
        HMONITOR main, POINT cursor, bool searchVisible);

    // The monitor a layout's placement rule picks: the foreground window's, the pointer's, or
    // the primary one.
    HMONITOR ChooseMonitor(Customization::MonitorRule rule);

    // The switcher's monitor, measured from Windows.
    Customization::GeometryInput MeasureGeometryInput(
        const std::vector<SwitcherEntry>& entries, int selected, bool searchVisible,
        Customization::MonitorRule rule = Customization::MonitorRule::Foreground);

    // Whether Windows apps are set to dark mode (Settings > Personalisation > Colours).
    bool AppsUseDarkMode();
    // Windows' Settings > Accessibility > Text size, as a factor (1.0–2.25).
    double TextScaleFactor();
}
