# Manual test plan

The checks that need a person at the screen: real keyboards, real mice, real apps, Narrator, other monitors. Automated tests (the `*Integration*` suites) cover the logic; this covers what only shows up on a real desktop. Run it on the Release build before every release and after any change to the hook, the overlay or activation.

Mark each line ✅ pass, ❌ fail (with a note), or — not tried (and why). Record each run at the end of this file.

Before you start: quit any other copy, then run `bin\x64\Release\AltTabPlus.UI\AltTabPlus_UI.exe` (or the unzipped portable build). Have at least five windows open from different apps, one of them minimised.

## 1. Core promise: never break the keyboard (blocks the release)

| # | Check | Result |
|---|---|---|
| 1.1 | Alt+Tab, release quickly: switches to the previous window with no overlay drawn. | |
| 1.2 | Hold Alt, Tab several times, release: switches to the selection. Alt+Shift+Tab goes back. | |
| 1.3 | After switching to Notepad, Explorer and Office/Edge with Alt+Tab, **the target's menu bar doesn't open** on Alt release (the mask key). | |
| 1.4 | Holding Alt alone, then releasing, behaves as in Windows (menu bar activation in Notepad). | |
| 1.5 | An app in the exclusion list (or a full-screen game) in front: Alt+Tab opens Windows' own switcher. | |
| 1.6 | Remote Desktop / a VM client in front (full screen): Alt+Tab goes to the remote session. | |
| 1.7 | End `AltTabPlus_UI.exe` in Task Manager **while the switcher is open**: Windows' Alt+Tab works immediately. | |
| 1.8 | Tray > Pause: Windows' Alt+Tab works. Resume: ours is back. | |
| 1.9 | Lock (Win+L), unlock: Alt+Tab works. Sleep and wake: Alt+Tab works. | |
| 1.10 | Sign in over Remote Desktop to the PC running it, then back at the console: Alt+Tab works in both. | |
| 1.11 | An administrator window in front: Windows' switcher opens (documented limit), and nothing is stuck afterwards. | |
| 1.12 | UK keyboard layout: Alt+Backtick (key left of 1) switches between two Edge windows. Repeat with a German layout (Alt+^). | |

## 2. Switching and search

| # | Check | Result |
|---|---|---|
| 2.1 | Ctrl+Alt+Tab opens sticky mode; Enter switches, Esc cancels and focus returns to where it was. | |
| 2.2 | Typing while open filters; matched letters are highlighted; Backspace widens again. | |
| 2.3 | IME: switch to Japanese input, type in the search, the composition shows and the result filters. | |
| 2.4 | `;` hint keys: letters appear, typing them switches. | |
| 2.5 | Filters: `@2`, `#2`, `app:code`, `tab:`, `closed:`; each shows a chip, clicking the chip removes it. | |
| 2.6 | Command palette (Ctrl+Alt+Space): run an action, start an app, go to a desktop. | |
| 2.7 | Window actions while open: Ctrl+W closes, Ctrl+M minimises, Ctrl+Shift+Delete asks before ending a process. | |
| 2.8 | The `?` cheat sheet shows the current bindings. | |

## 3. Mouse

| # | Check | Result |
|---|---|---|
| 3.1 | Hover selects, click switches, middle-click closes. | |
| 3.2 | Right-click a card: every action in the menu works. | |
| 3.3 | Hot corner, screen edge and a mouse side button open the switcher (set each in Settings > Keyboard & mouse). | |
| 3.4 | Canvas layout: drag a card, it stays there next time. | |
| 3.5 | Tray icon: left-click opens Settings, right-click menu items all work (Pause, Workspaces, Open settings folder, Quit). | |

## 4. Monitors, desktops and DPI

| # | Check | Result |
|---|---|---|
| 4.1 | Two monitors: the switcher opens on the monitor in use; "this monitor only" lists only its windows. | |
| 4.2 | Shift+←/→ moves the selected window to the other monitor. | |
| 4.3 | One per Monitor layout: arrows cross monitors; dragging a card to another monitor moves its window. | |
| 4.4 | Mixed DPI (100 % and 150 % or 200 %): cards, text and live previews are sharp and correctly placed on each. | |
| 4.5 | Virtual desktops: windows on other desktops show their desktop badge; switching to one moves to its desktop. | |
| 4.6 | Unplug or turn off a monitor while running: nothing ends up off-screen, the switcher still opens. | |

## 5. Tabs and the browser extension

| # | Check | Result |
|---|---|---|
| 5.1 | File Explorer and Edge tabs appear (Settings > Search & tabs) and switching to one selects that tab. | |
| 5.2 | The extension loaded unpacked in Edge, Chrome and Firefox: tabs appear instantly, private windows' tabs don't. | |
| 5.3 | Edge with two profiles and an installed PWA: each counts as its own app with "App identity: app ID". | |
| 5.4 | 30+ tabs in one window: the switcher still opens within its budget; no visible browser slowdown. | |
| 5.5 | Chrome, Firefox, Windows Terminal, Notepad tab strips (UI Automation): note which work. | |

## 6. Settings, designer and customisation

| # | Check | Result |
|---|---|---|
| 6.1 | Every settings page opens; search finds a setting on another page and opens More options, or the card it's inside, when needed. Home says whether AltTab+ is on and its cards open their pages; pages slide in (not with Windows' animation effects off); a card with sub-settings opens and closes with the mouse, Enter and Space, and the cards below glide. A card with › opens its page (Keyboard & mouse › All shortcuts); the first crumb, the back arrow, Alt+Left and the mouse's back button return; Narrator reads the breadcrumb. | |
| 6.2 | Change theme and layout: the switcher updates without a restart. | |
| 6.3 | Record a shortcut by pressing it; the new shortcut works at once. | |
| 6.4 | Customise this look › Card: drag from the Add palette and the Layers tree with a real mouse; save; the switcher uses it. | |
| 6.5 | Eyedropper picks a colour from the screen. | |
| 6.6 | Install a package from Settings > Appearance > More themes and layouts, and "Make a pack"; the dialogs read well. | |
| 6.7 | Gallery (More themes and layouts): browse, install, update. | |
| 6.8 | Theme with a transparent backdrop, an image and a video background: each looks right on screen. | |
| 6.9 | Switchers of your own on real shortcuts; workspace save and restore with apps that need starting (a browser, a Store app). | |
| 6.10 | Profiles > Add position: draw a place on the small monitor with a real mouse; its shortcut puts a window there. | |
| 6.11 | Settings in high contrast (black and white): every card, tile, key and the menu can be read. | |
| 6.12 | A controller, a precision touchpad and a touch screen: their settings are greyed out with a reason when the device isn't there, and usable once it is. | |

## 7. Accessibility

| # | Check | Result |
|---|---|---|
| 7.1 | Narrator: the switcher announces the selection as it moves, and the search box by name. | |
| 7.2 | Narrator: every settings page and the designer can be used by keyboard with sensible announcements. | |
| 7.3 | Windows text size 200 %: the settings window has no clipped or overlapping text. | |
| 7.4 | High contrast (Aquatic and Desert, i.e. black and white): switcher and settings use the system colours. | |
| 7.5 | "Animation effects" off: the switcher doesn't animate. | |

## 8. Install, upgrade, uninstall

| # | Check | Result |
|---|---|---|
| 8.1 | Fresh unzip on a PC that never ran it: first-run window, then everything above works. | |
| 8.2 | Unzip a new version over the old one's settings: settings, themes and layouts carry over. | |
| 8.3 | Start with Windows on: it starts after sign-in, once. | |
| 8.4 | `--uninstall --remove-settings`: data folder, startup entry and browser host registration are gone. | |

## Runs

| Date | Version | Machine (Windows build, monitors, DPI, layout) | Tester | Failures |
|---|---|---|---|---|
| | | | | |
