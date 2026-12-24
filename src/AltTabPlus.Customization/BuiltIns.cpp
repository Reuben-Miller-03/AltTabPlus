#include "BuiltIns.h"

// The built-in themes, layouts and keymaps, embedded as JSON so they ship inside the exe and
// can't be edited. Tests check every one loads without errors and that the themes pass the
// contrast checks in both light and dark mode.

namespace AltTabPlus::Customization
{
    const std::vector<BuiltInFile>& BuiltInThemes()
    {
        static const std::vector<BuiltInFile> themes = {
            {"windows-default", R"json({
  "version": 1,
  "name": "windows-default",
  "displayName": "Windows",
  "backdrop": {"type": "mica"}
})json"},
            {"light", R"json({
  "version": 1,
  "name": "light",
  "displayName": "Light",
  "basedOn": "windows-default",
  "mode": "light"
})json"},
            {"dark", R"json({
  "version": 1,
  "name": "dark",
  "displayName": "Dark",
  "basedOn": "windows-default",
  "mode": "dark"
})json"},
            {"oled-black", R"json({
  "version": 1,
  "name": "oled-black",
  "displayName": "OLED black",
  "basedOn": "dark",
  "colors": {
    "overlayBackground": "#000000",
    "overlayBorder": "#FFFFFF1F",
    "cardBackground": "#0A0A0A",
    "cardHover": "#161616",
    "cardSelected": "#202020",
    "cardPressed": "#101010",
    "searchBackground": "#0A0A0A",
    "shadow": "transparent"
  },
  "backdrop": {"type": "solid", "tint": "#000000", "tintOpacity": 1}
})json"},
            {"contrast", R"json({
  "version": 1,
  "name": "contrast",
  "displayName": "Bold contrast",
  "basedOn": "dark",
  "colors": {
    "overlayBackground": "#000000",
    "overlayBorder": "#FFFFFF",
    "cardBackground": "#000000",
    "cardHover": "#1A1A1A",
    "cardSelected": "#000000",
    "cardBorder": "#FFFFFF80",
    "selectedOutline": "#FFFF00",
    "textPrimary": "#FFFFFF",
    "textSecondary": "#E0E0E0",
    "searchBackground": "#000000",
    "matchHighlight": "#FFFF00",
    "badgeBackground": "#FFFF00",
    "hintBackground": "#00FFFF"
  },
  "backdrop": {"type": "solid", "tint": "#000000", "tintOpacity": 1},
  "shape": {"borderThickness": 2, "shadowDepth": 0},
  "typography": {"title": {"size": 15, "weight": 700}},
  "perAppAccent": false
})json"},
            {"glass", R"json({
  "version": 1,
  "name": "glass",
  "displayName": "Glass",
  "basedOn": "windows-default",
  "backdrop": {"type": "acrylic", "tintOpacity": 0.35, "blur": 60},
  "dark": {"colors": {
    "overlayBackground": "#1C1C1CB3",
    "cardBackground": "#FFFFFF14",
    "cardHover": "#FFFFFF1F",
    "cardSelected": "#FFFFFF2E"
  }},
  "light": {"colors": {
    "overlayBackground": "#F5F5F5B3",
    "cardBackground": "#FFFFFF66",
    "cardHover": "#FFFFFF8C",
    "cardSelected": "#FFFFFFCC"
  }},
  "shape": {"overlayRadius": 14, "cardRadius": 10, "thumbnailRadius": 8}
})json"},
            {"nord", R"json({
  "version": 1,
  "name": "nord",
  "displayName": "Nord",
  "mode": "dark",
  "colors": {
    "overlayBackground": "#2E3440F2",
    "overlayBorder": "#4C566A",
    "cardBackground": "#3B4252",
    "cardHover": "#434C5E",
    "cardSelected": "#4C566A",
    "cardPressed": "#3B4252",
    "cardBorder": "#4C566A",
    "selectedOutline": "#88C0D0",
    "textPrimary": "#ECEFF4",
    "textSecondary": "#D8DEE9",
    "searchBackground": "#3B4252",
    "searchPlaceholder": "#D8DEE9A0",
    "matchHighlight": "#EBCB8B",
    "badgeBackground": "#5E81AC",
    "hintBackground": "#A3BE8C",
    "closeButton": "#BF616A",
    "scrollbar": "#4C566A"
  },
  "backdrop": {"type": "solid", "tint": "{overlayBackground}", "tintOpacity": 1},
  "perAppAccent": false
})json"},
            {"solarized-light", R"json({
  "version": 1,
  "name": "solarized-light",
  "displayName": "Solarized light",
  "mode": "light",
  "colors": {
    "overlayBackground": "#FDF6E3F2",
    "overlayBorder": "#93A1A1",
    "cardBackground": "#EEE8D5",
    "cardHover": "#E4DDC8",
    "cardSelected": "#FDF6E3",
    "cardPressed": "#E4DDC8",
    "cardBorder": "#93A1A166",
    "selectedOutline": "#268BD2",
    "textPrimary": "#073642",
    "textSecondary": "#475B62",
    "searchBackground": "#EEE8D5",
    "searchPlaceholder": "#657B83",
    "matchHighlight": "#B58900",
    "badgeBackground": "#268BD2",
    "hintBackground": "#2AA198",
    "closeButton": "#DC322F",
    "scrollbar": "#93A1A1"
  },
  "backdrop": {"type": "solid", "tint": "{overlayBackground}", "tintOpacity": 1},
  "perAppAccent": false
})json"},
        };
        return themes;
    }

    const std::vector<BuiltInFile>& BuiltInLayouts()
    {
        static const std::vector<BuiltInFile> layouts = {
            {"grid", R"json({
  "version": 1,
  "name": "grid",
  "displayName": "Grid",
  "arrangement": "grid",
  "placement": {"maxWidth": "90%", "maxHeight": "80%", "maxColumns": 6, "maxRows": 3, "overflow": "shrink"},
  "card": {"width": 220, "height": 170, "spacing": 12,
           "elements": ["icon", "title", "preview", "badges", "closeButton"], "iconPosition": "top"},
  "search": {"mode": "onType", "position": "top"},
  "previews": {"quality": "live", "maxLive": 30}
})json"},
            {"search-list", R"json({
  "version": 1,
  "name": "search-list",
  "displayName": "Search list",
  "arrangement": "list",
  "placement": {"maxWidth": "60%", "maxHeight": "70%", "maxRows": 12},
  "card": {"width": 720, "height": 44, "spacing": 2, "padding": 8,
           "elements": ["icon", "title", "appName", "badges"], "iconPosition": "left"},
  "search": {"mode": "always", "position": "top", "placeholder": "Search windows"},
  "previews": {"quality": "icon", "maxLive": 0}
})json"},
            {"compact", R"json({
  "version": 1,
  "name": "compact",
  "displayName": "Compact",
  "arrangement": "row",
  "placement": {"maxWidth": "90%", "maxHeight": "30%", "overflow": "shrink"},
  "card": {"width": 88, "height": 88, "spacing": 6, "padding": 10, "elements": ["icon", "hintKey"]},
  "search": {"mode": "hidden"},
  "previews": {"quality": "icon", "maxLive": 0}
})json"},
            {"filmstrip", R"json({
  "version": 1,
  "name": "filmstrip",
  "displayName": "Filmstrip",
  "arrangement": "filmstrip",
  "placement": {"maxWidth": "85%", "maxHeight": "80%"},
  "card": {"width": 200, "height": 140, "spacing": 10, "elements": ["icon", "title", "preview"]},
  "filmstrip": {"featuredFraction": 0.7},
  "previews": {"quality": "live", "maxLive": 20}
})json"},
            {"preview-wall", R"json({
  "version": 1,
  "name": "preview-wall",
  "displayName": "Preview wall",
  "arrangement": "spread",
  "placement": {"maxWidth": "100%", "maxHeight": "100%", "margin": 24, "screenMargin": 0},
  "card": {"spacing": 24, "elements": ["preview", "icon", "title", "hintKey"]},
  "search": {"mode": "always", "position": "top"},
  "previews": {"quality": "live", "maxLive": 40}
})json"},
            {"carousel", R"json({
  "version": 1,
  "name": "carousel",
  "displayName": "Carousel",
  "arrangement": "carousel",
  "placement": {"maxWidth": "95%", "maxHeight": "75%"},
  "card": {"width": 560, "height": 380, "spacing": 16, "elements": ["icon", "title", "preview", "badges", "closeButton"]},
  "carousel": {"shape": "row", "sideCards": 3, "sideScale": 0.62, "tilt": 0, "overlap": 0},
  "previews": {"quality": "live", "maxLive": 12}
})json"},
            {"cover-flow", R"json({
  "version": 1,
  "name": "cover-flow",
  "displayName": "Cover flow",
  "arrangement": "carousel",
  "placement": {"maxWidth": "95%", "maxHeight": "80%"},
  "card": {"width": 600, "height": 410, "spacing": 24, "elements": ["icon", "title", "preview", "badges", "closeButton"]},
  "carousel": {"shape": "row", "sideCards": 4, "sideScale": 0.86, "tilt": 55, "overlap": 0.4},
  "previews": {"quality": "live", "maxLive": 12}
})json"},
            {"stack", R"json({
  "version": 1,
  "name": "stack",
  "displayName": "3D stack",
  "arrangement": "carousel",
  "placement": {"maxWidth": "90%", "maxHeight": "88%"},
  "card": {"width": 760, "height": 500, "spacing": 10, "elements": ["icon", "title", "preview", "badges", "closeButton"]},
  "carousel": {"shape": "stack", "sideCards": 6, "sideScale": 0.9, "tilt": 0, "overlap": 0.93},
  "previews": {"quality": "live", "maxLive": 12}
})json"},
            {"canvas", R"json({
  "version": 1,
  "name": "canvas",
  "displayName": "Canvas",
  "arrangement": "canvas",
  "placement": {"maxWidth": "100%", "maxHeight": "100%", "margin": 24, "screenMargin": 0},
  "card": {"spacing": 16, "elements": ["preview", "icon", "title", "closeButton"]},
  "canvas": {"snap": 16},
  "search": {"mode": "onType", "position": "top"},
  "behaviour": {"sticky": true},
  "previews": {"quality": "live", "maxLive": 40}
})json"},
            {"per-monitor", R"json({
  "version": 1,
  "name": "per-monitor",
  "displayName": "One per monitor",
  "arrangement": "grid",
  "placement": {"monitor": "each", "maxWidth": "80%", "maxHeight": "70%", "maxColumns": 5, "overflow": "shrink"},
  "card": {"width": 200, "height": 150, "elements": ["icon", "title", "preview", "badges"]},
  "search": {"mode": "onType"}
})json"},
        };
        return layouts;
    }

    const std::vector<BuiltInFile>& BuiltInKeymaps()
    {
        static const std::vector<BuiltInFile> keymaps = {
            {"windows", R"json({
  "version": 1,
  "name": "windows",
  "displayName": "Windows",
  "bindings": [
    {"keys": "Alt+Tab", "command": "switcher.open"},
    {"keys": "Alt+Shift+Tab", "command": "switcher.openReverse"},
    {"keys": "Alt+Backtick", "command": "switcher.openCurrentApp"},
    {"keys": "Ctrl+Alt+Tab", "command": "switcher.openSticky"},
    {"keys": "Ctrl+Alt+Space", "command": "palette.open"},
    {"keys": "Tab", "command": "switcher.next"},
    {"keys": "Shift+Tab", "command": "switcher.previous"},
    {"keys": "Backtick", "command": "switcher.next"},
    {"keys": "Shift+Backtick", "command": "switcher.previous"},
    {"keys": "Enter", "command": "switcher.activate"},
    {"keys": "Escape", "command": "switcher.cancel"},
    {"keys": "Left", "command": "nav.left"},
    {"keys": "Right", "command": "nav.right"},
    {"keys": "Up", "command": "nav.up"},
    {"keys": "Down", "command": "nav.down"},
    {"keys": "Home", "command": "nav.first"},
    {"keys": "End", "command": "nav.last"},
    {"keys": "PageUp", "command": "nav.pageUp"},
    {"keys": "PageDown", "command": "nav.pageDown"},
    {"keys": "1", "command": "switcher.select1"},
    {"keys": "2", "command": "switcher.select2"},
    {"keys": "3", "command": "switcher.select3"},
    {"keys": "4", "command": "switcher.select4"},
    {"keys": "5", "command": "switcher.select5"},
    {"keys": "6", "command": "switcher.select6"},
    {"keys": "7", "command": "switcher.select7"},
    {"keys": "8", "command": "switcher.select8"},
    {"keys": "9", "command": "switcher.select9"},
    {"keys": "Delete", "command": "window.close"},
    {"keys": "Ctrl+W", "command": "window.close"},
    {"keys": "Ctrl+Q", "command": "app.closeAll"},
    {"keys": "Ctrl+M", "command": "window.minimize"},
    {"keys": "Ctrl+X", "command": "window.toggleMaximize"},
    {"keys": "Ctrl+Shift+Delete", "command": "process.terminate"},
    {"keys": "Shift+Left", "command": "window.moveToMonitor.previous"},
    {"keys": "Shift+Right", "command": "window.moveToMonitor.next"},
    {"keys": "Ctrl+P", "command": "window.togglePin"},
    {"keys": "Shift+Slash", "command": "help.cheatSheet"},
    {"keys": "Backspace", "command": "search.deleteChar"},
    {"keys": "Ctrl+Backspace", "command": "search.deleteWord"},
    {"keys": "Ctrl+F", "command": "search.focus"},
    {"keys": "Semicolon", "command": "hints.toggle"},
    {"keys": "Ctrl+Shift+M", "command": "filter.currentMonitor"},
    {"keys": "Ctrl+Shift+A", "command": "filter.app.current"},
    {"keys": "Ctrl+Shift+D", "command": "filter.desktop.current"},
    {"keys": "Ctrl+Shift+T", "command": "filter.tabs"},
    {"keys": "Ctrl+Shift+H", "command": "filter.closed"},
    {"keys": "Ctrl+Shift+Backspace", "command": "filter.clear"},
    {"keys": "Ctrl+Shift+S", "command": "sort.cycle"},
    {"keys": "Ctrl+Shift+Left", "command": "window.snap.left"},
    {"keys": "Ctrl+Shift+Right", "command": "window.snap.right"},
    {"keys": "Ctrl+Shift+Up", "command": "window.snap.top"},
    {"keys": "Ctrl+Shift+Down", "command": "window.snap.bottom"},
    {"keys": "Ctrl+Shift+C", "command": "window.center"},
    {"keys": "Ctrl+Shift+Z", "command": "window.restorePlacement"},
    {"keys": "Ctrl+1", "command": "window.snap.leftThird"},
    {"keys": "Ctrl+2", "command": "window.snap.centreThird"},
    {"keys": "Ctrl+3", "command": "window.snap.rightThird"},
    {"keys": "Ctrl+4", "command": "window.snap.leftTwoThirds"},
    {"keys": "Ctrl+5", "command": "window.snap.rightTwoThirds"},
    {"keys": "Ctrl+Space", "command": "window.mark"},
    {"keys": "Ctrl+A", "command": "window.markAll"},
    {"keys": "Ctrl+E", "command": "window.tile"},
    {"keys": "Ctrl+G", "command": "set.toggle"},
    {"keys": "Ctrl+U", "command": "window.toggleMute"},
    {"keys": "Ctrl+Shift+Space", "command": "window.peek"},
    {"keys": "Ctrl+T", "command": "window.toggleTopmost"},
    {"keys": "Ctrl+C", "command": "window.copyTitle"},
    {"keys": "Ctrl+N", "command": "app.newWindow"},
    {"keys": "Ctrl+O", "command": "app.openLocation"},
    {"keys": "Ctrl+Right", "command": "group.expand"},
    {"keys": "Ctrl+Left", "command": "group.collapse"}
  ]
})json"},
            {"vim", R"json({
  "version": 1,
  "name": "vim",
  "displayName": "Vim",
  "basedOn": "windows",
  "bindings": [
    {"keys": "H", "command": "nav.left"},
    {"keys": "J", "command": "nav.down"},
    {"keys": "K", "command": "nav.up"},
    {"keys": "L", "command": "nav.right"},
    {"keys": "G", "command": "nav.first"},
    {"keys": "Shift+G", "command": "nav.last"},
    {"keys": "Ctrl+D", "command": "nav.pageDown"},
    {"keys": "Ctrl+U", "command": "nav.pageUp"},
    {"keys": "X", "command": "window.close"},
    {"keys": "Slash", "command": "search.focus"}
  ]
})json"},
            {"emacs", R"json({
  "version": 1,
  "name": "emacs",
  "displayName": "Emacs",
  "basedOn": "windows",
  "bindings": [
    {"keys": "Ctrl+N", "command": "switcher.next"},
    {"keys": "Ctrl+P", "command": "switcher.previous"},
    {"keys": "Ctrl+F", "command": "nav.right"},
    {"keys": "Ctrl+B", "command": "nav.left"},
    {"keys": "Ctrl+A", "command": "nav.first"},
    {"keys": "Ctrl+E", "command": "nav.last"},
    {"keys": "Ctrl+V", "command": "nav.pageDown"},
    {"keys": "Ctrl+G", "command": "switcher.cancel"},
    {"keys": "Ctrl+Shift+P", "command": "window.togglePin"},
    {"keys": "Ctrl+S", "command": "search.focus"}
  ]
})json"},
            {"macos", R"json({
  "version": 1,
  "name": "macos",
  "displayName": "macOS",
  "basedOn": "windows",
  "bindings": [
    {"keys": "Win+Tab", "command": "switcher.open"},
    {"keys": "Win+Shift+Tab", "command": "switcher.openReverse"},
    {"keys": "Win+Backtick", "command": "switcher.openCurrentApp"},
    {"keys": "Ctrl+H", "command": "window.minimize"}
  ]
})json"},
        };
        return keymaps;
    }
}
