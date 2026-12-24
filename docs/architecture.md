# Architecture

A short tour for contributors.

## The pieces

```
AltTabPlus.UI (WinUI 3 app)          AltTabPlus.TestBed (headless console switcher)
        │                                      │
        └──────────────┬───────────────────────┘
                       ▼
              AltTabPlus.Engine          EngineCore, Switcher state machine, activation, window
                       │                 actions, rules, app config, safe mode, updates
   ┌──────────┬────────┼───────────┬──────────────┬──────────────┐
   ▼          ▼        ▼           ▼              ▼              ▼
 Input   WindowModel  Search   Thumbnails   Customization ──► Settings
   │          │                                                  │
   └──────────┴──────────────────► Common ◄──────────────────────┘
```

Each box under `src/` is a static library with its own namespace (`AltTabPlus::Input`, …):

| Library | What it does | Talks to Windows? |
|---|---|---|
| `Common` | logging, asserts, timing, ETW tracing, event bus, lock-free queues, message threads, local named-pipe server and client, crash handler, localisation, version, zip writing and hardened zip reading (zlib) | a little (threads, crash dumps) |
| `Input` | key chords, keymaps, the command registry, `HookFilter` (every pass/swallow decision), the keyboard and mouse hooks | only `InputSystem` |
| `WindowModel` | which windows are switchable (eligibility), MRU order, WinEvent tracking, icons, monitors and virtual desktops | through `IWindowSystem` |
| `Search` | fzf-style fuzzy matching and ranking | no |
| `Thumbnails` | DWM live-preview placement and lifetime; last-frame pictures of windows for minimised previews (Windows.Graphics.Capture on its own thread) | through `IDwmThumbnailApi` and `ISnapshotCapturer` |
| `Settings` | JSON, the settings registry, validation, versioned config files, file watching | files only |
| `Customization` | themes, layouts (and the layout geometry engine), keymap files, rules, profiles, schemas, the built-ins, packages | files only (packages) |
| `Engine` | ties it together: `EngineCore`, `Switcher`, activation fallback chain, window actions, app config | through interfaces |

Everything that isn't a raw OS call sits behind an interface and is unit-tested against fakes (`tests/AltTabPlus.Tests/<Library>/`).

## Three threads

1. **Input thread** owns only the low-level keyboard hook (and the mouse hook while a mouse trigger is set). The hook proc classifies the key, asks `HookFilter` whether to swallow it from state it already has, pushes an event onto a lock-free queue and wakes the engine. Nothing else: Windows silently removes hooks that are slow.
2. **Engine thread** owns all state: the window tracker (fed by WinEvent hooks), the `Switcher` state machine, search, rules, the keymap. It turns input events into commands, runs them, and publishes an immutable `StateSnapshot` after each change.
3. **UI thread** renders snapshots. `OverlayWindow` builds a view from the snapshot (`Engine::BuildOverlayView`) with positions from the layout geometry and colours from theme tokens, and sends user actions back as commands (`EngineCore::PostCommand`). A per-monitor layout (`placement.monitor: "each"`) gives the geometry one panel per monitor; the main `OverlayWindow` draws panel 0 and owns one more overlay per other panel, each drawing its part of the same snapshot (`Engine::PanelSnapshot`) and naming entries by their index in the whole list. The UI never calls Win32 on other apps' windows (DWM thumbnails, through `Thumbnails`, are the exception).

A **Devices thread** (`Input::DeviceInput`) runs only while a touchpad, touch screen or controller setting is on: it reads raw input and posts commands.

Minimised windows aren't drawn by Windows, so the app keeps a picture of each window: the engine calls its picture handler (`EngineCore::SetPictureHandler`) when a listed window loses the foreground or starts minimising, and once for every open window at startup; `Thumbnails::WindowSnapshots` captures one downscaled frame on its own below-normal **Snapshots thread** (asleep with nothing to do) and keeps the 24 most recent in memory; the overlay draws a card's picture under its live thumbnail, or alone for a minimised window.

## Opening the switcher

1. Alt+Tab reaches the hook. `HookFilter` matches it against the keymap's global bindings, swallows it, and queues a `Command` input event.
2. The engine runs `switcher.open`: the `Switcher` goes Idle → Opening, takes the window list from the tracker, applies rules and grouping, selects the second window, and starts the show-delay timer.
3. If Alt is released before the delay, it's a quick switch: activate and go back to Idle without drawing.
4. Otherwise Opening → Visible; the snapshot reaches the UI, which shows the overlay without taking focus.
5. While open, keys come in as events; `CompiledKeymap::LookupWhileOpen` turns them into commands, unbound keys become search text.
6. Releasing Alt (or Enter, or a click) activates the selection through the fallback chain (restore → `SetForegroundWindow` → `AttachThreadInput` → masked Alt → flash), each step verified.

## Customisation pipeline

Files are read by `Customization::Catalog` (built-ins embedded in the exe, then user files in the settings folder, then installed packages in `packages/<id>/`; `basedOn` chains merged; file references made absolute against each file's own folder, `asset:` against its package), parsed by loaders that report problems instead of failing, then:

- the theme is resolved for light or dark and the system accent into concrete colours (`ResolveTheme`),
- the layout plus the monitor and the entries become rectangles (`ComputeLayout`), which also drive arrow-key navigation,
- the keymap is compiled and checked for conflicts.

Packages (`Customization/Package.h`) are zips checked as a whole before anything is written (archive caps and names through `Common::ZipArchive`, manifest, every file with its loader, assets by content, references), then unpacked into a staging folder and swapped in. The UI runs inspect, install and export on the thread pool. The gallery (`Customization/Gallery.h` for the index and its checks, `Engine/GalleryClient.h` for reading it over `Engine/Http.h` or from a folder) downloads a package, checks its size and SHA-256 against the index, and hands it to the same install prompt.

The same loaders generate the JSON Schemas in `schemas/` (`JsonReader` has a schema mode), so the schemas can't drift from what's accepted. Every setting is declared once in `CoreSettings.cpp`; the settings window and the schema are generated from that declaration.

## Resilience

- Every exit path unhooks: normal exit, `Crash::Install`'s emergency cleanups on any crash, and Windows itself removing hooks with the process.
- A watchdog probes the hook and reinstalls it if Windows dropped it; lock, sleep and Remote Desktop changes reinstall hooks and rescan.
- Missed key-ups (Alt released while something else had focus) are caught by checking the physical key state; a sticky switcher times out.
- Three crashes in ten minutes start safe mode.
- Config files keep a last-good copy; broken ones are set aside, never fatal.

## Tabs and the Integrations thread

**`AltTabPlus.Integrations`** reads other apps' tabs over UI Automation (`ITabSource`) on its own **Integrations thread**, started only while tabs are on. It's the only place that reads other apps' UI; the engine never waits on it, every call has a deadline, and a failing app is switched off rather than allowed to stall anything. Switcher entries have a kind (window or tab), so search, layouts and commands treat them alike.

**The browser extension provider** gets tabs without reading the browser's UI. The extension (`extensions/browser/background.js`) sends each normal window's tabs over native messaging to `AltTabPlus.TabHost.exe`, which the browser starts (one per profile) and which forwards the messages to the app's message-mode named pipe `\\.\pipe\AltTabPlus.Tabs.<session>` (this user only, local only, and the client must be the host exe). While the app isn't running the host waits on the app's `Local\AltTabPlus.Tabs.Ready.<session>` event, so neither side polls. In the app, `ExtensionBridge` (its own "Extension" thread, asleep in `WaitForMultipleObjects`) keeps each browser's lists, pairs the extension's windows with the top-level windows of the browser's process (`MatchBrowserWindows`: caption starts with the selected tab's title, visible frame matches the bounds, earlier pairs win ties) and tells the engine which windows changed; the engine then reads them through `TabService` like any source. `ExtensionTabSource` is first in the list and applies only to windows the extension reported, so the UI Automation sources still cover the rest. While `tabs.extension` is on, the engine registers the host under HKCU (`Integrations/BrowserHost.h`); turning it off or `--uninstall` removes only keys that point at our manifests.

## Automation and plugins

`Engine/Automation.h` is the JSON protocol (pure, tested with a fake target); `Engine/AutomationServer.h` serves it on `\\.\pipe\AltTabPlus.Automation.<session>` with `Common::PipeServer` (the same server the browser bridge uses) and handles requests and events on its own "Automation" thread, so the engine only ever posts to it. `EngineAutomation` connects it to `EngineCore` (`ActivateWindow`, `SetForegroundHandler`, `AddPluginAction`, `SetPluginActionHandler`). Plugins are other processes: their actions are `plugin.run:` commands, listed in the palette while offered. The app owns it while `automation.enabled` is on; `AltTabPlus.Cli` is a client. Protocol: `website/docs/reference/scripting/`.

## Palette, presets and workspaces

- **Palette entries** (`Engine/Palette.h`) are entry kinds next to windows and tabs (commands, apps, desktops, recently closed windows), so search, layouts and the overlay treat them alike; running one is `Switcher::RunPaletteItem`.
- **Switcher presets** (`Customization/Presets.h`) register a `switcher.open:<name>` command each; their layouts and themes are loaded with the main ones (`EngineCore::LoadPresetLooks`) and the switcher applies a preset to one opening only.
- **Workspaces** (`Customization/Workspaces.h`, `Engine/WorkspaceRestore.h`): saving and planning are pure; the engine places windows through `IWindowActions::Place` and waits for started apps on the window list's change events with a one-shot timeout, never by polling.
- **Backgrounds** play only while the overlay shows, so idle cost stays zero; **packages** are validated files with no code.

## Rules that don't bend

- The hook proc decides swallow or pass from state it already has, then queues the event. It never blocks, allocates or logs.
- Every exit path unhooks, and anything that changes system state registers an undo.
- No polling: every thread is asleep when nothing happens.
- The UI never parses JSON or decides geometry. Layout rectangles are computed once, in C++, and used for the cards, the thumbnails and the arrow keys alike.
- Only documented Windows interfaces.
- Themes, layouts and packages are data: no scripts or executable content.

## Performance budgets

They hold for every built-in layout and theme.

| Metric | Budget |
|---|---|
| Hook proc | < 50 µs p99 |
| Alt+Tab to the overlay's first frame | < 33 ms p95 |
| First frame, Search List layout | < 16 ms p95 |
| First frame, Preview Wall with 30 live previews | < 50 ms p95 |
| Quick switch (no overlay) | < 30 ms |
| Search, 500 windows | < 1 ms |
| Search, 500 windows and 500 tabs | < 2 ms |
| Card template geometry, 500 cards of 20 elements | < 2 ms |
| Reading one window's tabs | < 150 ms deadline, never delays the first frame |
| Theme or layout change while open | < 100 ms |
| Startup to ready | < 500 ms |
| Idle CPU | 0.0 % |
| Idle working set | < 80 MB |

Pure-logic budgets are checked by the Release tests; `AltTabPlus_UI.exe --benchmark report.md` measures first frames ([latest results](benchmark.md)).

## Where to start reading

- `src/AltTabPlus.Input/HookFilter.h`: the class comment explains the key-handling rules.
- `src/AltTabPlus.Engine/Switcher.h`: the state machine.
- `src/AltTabPlus.Engine/EngineCore.h`: the API the UI uses.
- `AltTabPlus.UI/OverlayWindow.xaml.cpp`: how a snapshot becomes pixels.
- `AltTabPlus.UI/SettingsShell.xaml` and `SettingsWindow.cpp`: the settings window. The XAML holds the structure and one card template per kind of setting; `SettingsWindow` turns registry settings into `SettingItem` view models (two-way `x:Bind`). Each setting's `SettingControl` picks its template (percent, named amounts, picture tiles, app list, positions). Parts that aren't plain settings, placed among a page's cards, are their own XAML `UserControl`s (`ShortcutsPage.xaml`, `RulesPage.xaml`, `ProfilesPage.xaml`, `BackupPage.xaml`, `LookPicker.xaml`, `AppListEditor.xaml`, `PositionsPage.xaml`, `DocumentEditorPage.xaml` for a theme's or layout's fields, …) talking to the window through `SettingsHost.h`, with forms as `ContentDialog` subclasses, all drawn with the same card (`SettingCard.xaml`). The layout designer is `DesignerView.xaml` (command bar, Quick/Layers/Add, canvas, grouped Properties from `Customization::InspectorProperties`), shown as the Card tab of Appearance › Customise this look (`SettingsWindow::ShowDesignerPage`, in `DesignerHost` beside the page scroller); what's on its canvas, and the overlay, are drawn in code because their content comes from the layout engine.
