<div align="center">

<img src="website/static/img/logo.svg" alt="AltTab+ logo" width="96">

# AltTab+

A fast, customisable replacement for the Windows 11 Alt+Tab switcher, built with C++20 and WinUI 3.

![Platform](https://img.shields.io/badge/platform-Windows%2011-blue)
![Language](https://img.shields.io/badge/language-C%2B%2B20-orange)
![UI](https://img.shields.io/badge/UI-WinUI%203-purple)
![Architecture](https://img.shields.io/badge/architecture-x64-darkgreen)

</div>

---

Press Alt+Tab as usual. AltTab+ (AltTabPlus in the code) shows your windows faster and lets you do much more with them, while every exit path, crashes included, hands Alt+Tab back to Windows.

## What it does

- **Switch like Windows, only faster.** A quick Alt+Tab switches without drawing anything; holding Alt shows the switcher in well under a frame budget (see [the benchmark](docs/benchmark.md)).
- **Find windows by typing.** Fuzzy search over titles and app names while the switcher is open, with hint keys (one or two letters per window) for keyboard-only switching.
- **Act on windows.** Close, minimise, maximise, move to another monitor, pin, end a hung process, all from the switcher.
- **Seven layouts, eight themes, or your own.** From a plain search list to a wall of live previews or a canvas you arrange yourself; themes are design-token JSON with light/dark variants, contrast checks and Mica/Acrylic backdrops. Edit them in the settings window or in VS Code with schema completion.
- **Every shortcut is yours.** Rebind anything, including Alt+Tab itself, record shortcuts by pressing them, use Caps Lock+Tab style hold keys, or bind a key to bring up a particular app.
- **Multi-monitor and virtual desktops.** Open on the monitor you're working on, show only its windows, group by monitor, app or desktop, and use a different layout on portrait screens.
- **Per-app rules and profiles.** Hide, pin, rename, recolour or group particular apps; let games keep Windows' Alt+Tab; switch whole sets of settings automatically by monitor count, power, time of day or the app in front.
- **Mouse too.** Hover to select, click to switch, right-click for every action, or open the switcher from a hot corner, a screen edge or a mouse button.
- **Careful with your PC.** No polling: it does nothing while idle. Safe mode after repeated crashes. Backups, sync via OneDrive, a portable build, and a clean uninstall.

## Get it

**0.12.0 is a beta.** Download the installer or the portable zip from [Releases](https://github.com/Reuben-Miller-03/AltTabPlus/releases). The files aren't signed yet, so Windows SmartScreen may warn you; [the install guide](https://reuben-miller-03.github.io/AltTabPlus/documentation/get-started/install) explains it, and the [changelog](https://reuben-miller-03.github.io/AltTabPlus/changelog/0.12.0) lists the known issues.

The installer works over administrator windows and updates itself. For the portable zip, unzip it anywhere and run `AltTabPlus_UI.exe`. It lives in the notification area; click its icon for Settings. The portable build keeps its settings in a `data` folder next to the exe.

Requires Windows 11 (Windows 10 21H2 or later should work) on x64.

## Roadmap

Everything planned before 1.0 is built: tabs from browsers and File Explorer, the settings window with profiles and diagnostics, the visual layout designer, image and video backgrounds, shareable packages and a gallery, the command palette, switcher presets, learned search, placement actions, recently closed windows and workspaces. See the [changelog](CHANGELOG.md).

Still to come:

1. **Version 1.0**: signed builds, a winget package and the browser extension in the browser stores.
2. **More apps' tabs checked by hand**: Chrome, Firefox, Windows Terminal and Notepad can be turned on today but are still marked "not checked yet".

## Documentation

**Read it at [reuben-miller-03.github.io/AltTabPlus](https://reuben-miller-03.github.io/AltTabPlus/).** The site is built with Docusaurus from [`website/`](website) (`npm ci`, then `npm start` there; it needs Node.js 20+). Its pages, written in MDX:

- [Documentation](website/docs/documentation): installing, switching, search, every settings page, themes, layouts, rules and profiles.
- [Reference](website/docs/reference): every setting, command and shortcut, the file formats and scripting.
- [FAQ](website/docs/help/faq.mdx): administrator windows, games, Remote Desktop and more.
- [Privacy](website/docs/help/privacy.mdx): what AltTabPlus keeps on your PC and the two things that go online.
- [Changelog](website/changelog): a page per version.
- [Architecture](docs/architecture.md) and [contributing](CONTRIBUTING.md) for developers.
- [Security](SECURITY.md): how to report a vulnerability.

## Building

Visual Studio 2026 with the C++ desktop and WinUI workloads, then from a Developer PowerShell:

```powershell
msbuild AltTabPlus.slnx -t:restore -p:RestorePackagesConfig=true -p:Platform=x64
msbuild AltTabPlus.slnx -p:Configuration=Debug -p:Platform=x64 -m
.\bin\x64\Debug\AltTabPlus.Tests.exe --gtest_filter=-*Integration*
```

See [CONTRIBUTING.md](CONTRIBUTING.md) for the details.

## Licence

[MIT](LICENSE).
