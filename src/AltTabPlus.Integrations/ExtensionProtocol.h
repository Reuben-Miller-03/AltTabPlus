#pragma once

#include <Windows.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.WindowModel/Icons.h"

namespace AltTabPlus::Integrations
{
    // What the AltTab+ extensions report (extensions/browser/background.js for browsers,
    // extensions/vscode/extension.js for VS Code and the editors made from it). Titles, and only
    // when the app asked for them (OptionsCommand): small pictures of site icons, and addresses.
    // Everything here came from another process, so the parser caps sizes and ignores what it
    // doesn't know.
    struct BrowserTab
    {
        std::int64_t id = 0; // the browser's tab id, unique for the browser session
        int index       = 0; // position in the strip
        std::wstring title;
        bool active = false; // the window's selected tab
        std::string iconKey; // names a picture from an Icons message; empty = none
        std::string address; // only while asked for, and only http(s) (see IsWebAddress)

        bool operator==(const BrowserTab&) const = default;
    };

    struct BrowserWindow
    {
        std::int64_t id = 0;
        std::wstring name; // editors: the folder or workspace open in it, which its title shows
        bool focused   = false;
        bool minimized = false;
        int left = 0, top = 0, width = 0, height = 0; // the browser's screen coordinates (DIPs)
        std::vector<BrowserTab> tabs;

        std::wstring ActiveTitle() const;
        bool operator==(const BrowserWindow&) const = default;
    };

    struct ExtensionMessage
    {
        enum class Kind : std::uint8_t
        {
            Invalid, // not JSON, or not an object with a known type (see error)
            Hello,   // from the host: the browser it speaks for
            State,   // from the extension: every normal window with its tabs
            Icons,   // from the extension: pictures that State messages name
        };
        Kind kind        = Kind::Invalid;
        DWORD browserPid = 0;                                                     // Hello
        std::wstring browserExe;                                                  // Hello
        bool editor = false;                                                      // Hello: a code editor, not a browser
        std::vector<BrowserWindow> windows;                                       // State
        std::map<std::string, std::shared_ptr<const WindowModel::AppIcon>> icons; // Icons
        std::string error;
    };

    inline constexpr std::size_t kMaxBrowserWindows = 200;
    inline constexpr std::size_t kMaxTabsPerWindow  = 2000;
    inline constexpr std::size_t kMaxTitleLength    = 512;
    inline constexpr int kSiteIconSize              = 32; // pixels; sent as raw RGBA, so nothing decodes images
    inline constexpr std::size_t kMaxIconsPerClient = 500;
    inline constexpr std::size_t kMaxAddressLength  = 2048;

    // An http or https address with nothing in it that could be read as more than one command-line
    // argument (browsers report addresses percent-encoded, so real ones pass).
    bool IsWebAddress(std::string_view address);

    ExtensionMessage ParseExtensionMessage(std::string_view json);

    // Commands to the extension.
    std::string ActivateTabCommand(std::int64_t windowId, std::int64_t tabId);
    std::string CloseTabCommand(std::int64_t tabId);
    // What the extension should send besides titles. Sent once it's connected; it answers with the
    // current state (and icons).
    std::string OptionsCommand(bool icons, bool addresses);

    // A top-level window of the browser's process, as Windows sees it.
    struct WindowCandidate
    {
        HWND hwnd = nullptr;
        std::wstring title;
        RECT frame{};         // visible frame, physical pixels
        double scale   = 1.0; // the window's DPI / 96
        bool minimized = false;
    };

    // Pairs the extension's windows with real windows (the extension can't see window handles).
    // The window title starts with the selected tab's title; the visible frame matches the
    // browser's bounds; a pair seen before wins ties. Each window and candidate is used once;
    // an extension window without a convincing candidate is left out. Pure.
    std::map<std::int64_t, HWND> MatchBrowserWindows(const std::vector<BrowserWindow>& windows,
                                                     const std::vector<WindowCandidate>& candidates,
                                                     const std::map<std::int64_t, HWND>& previous);
}
