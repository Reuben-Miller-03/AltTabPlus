# Contributing

Thanks for helping. Bug reports, themes, layouts, keymaps, translations and code are all welcome.

## Reporting a security problem

Not in a public issue: see [SECURITY.md](SECURITY.md).

## Reporting a bug

Open an issue with what you did, what happened and what you expected, your Windows version, and the AltTabPlus version (first line of the log). Attach the log (`%LOCALAPPDATA%\AltTabPlus\logs\AltTabPlus.log`, or `data\logs` for the portable build) and, after a crash, the newest file from `crashes\` next to it. Crash dumps can contain window titles; look before you share.

## Themes, layouts and keymaps

See the [file formats](website/docs/reference/file-formats/index.mdx) on the docs site. To propose one as a built-in, add its JSON to `src/AltTabPlus.Customization/BuiltIns.cpp`; `BuiltInsTests` checks that it loads cleanly and that themes pass the contrast checks in light and dark mode. Choose it in the app, run `AltTabPlus_UI.exe --preview-snapshot shot.png` and include the picture.

## Translations

`strings/en-US.json` lists every string. German (`de`), French (`fr`), Spanish (`es`) and Simplified Chinese (`zh-Hans`) are there already: corrections from native speakers are welcome. For another language, copy `en-US.json` to `strings/<language>.json` (e.g. `it.json`; add a region only where it changes the text, e.g. `pt-BR.json`) and translate the values, keeping `{0}`-style placeholders; text that is left out stays English. The language is then in the list in Settings > System after a restart. `Translations.MatchTheEnglishStrings` checks ids, placeholders and access keys. The pseudo-locale `qps-ploc` shows any text that isn't translatable yet.

## Code

### Setup

- Windows 11, Visual Studio 2026 with **Desktop development with C++** and the **WinUI application development** workload. Dependencies come from vcpkg (bundled with Visual Studio) and NuGet on the first build.
- Keep the checkout path short (e.g. `C:\src\AltTabPlus`): NuGet and vcpkg folders go deep, and long paths hit Windows' 260-character limit.

```powershell
# From a Developer PowerShell
msbuild AltTabPlus.slnx -t:restore -p:RestorePackagesConfig=true -p:Platform=x64
msbuild AltTabPlus.slnx -p:Configuration=Debug -p:Platform=x64 -m
.\bin\x64\Debug\AltTabPlus.Tests.exe --gtest_filter=-*Integration*   # unit tests
.\bin\x64\Debug\AltTabPlus.Tests.exe --gtest_filter=*Integration*    # the real keyboard hook and real windows; don't type
```

Run the app with `bin\x64\Debug\AltTabPlus.UI\AltTabPlus_UI.exe` (quit any other copy first). `AltTabPlus.TestBed` is a console switcher that prints what the overlay would show, handy for engine work.

There is deliberately no cloud CI, so build and run the unit tests before sending a pull request.

### Rules

[docs/architecture.md](docs/architecture.md) explains how the pieces fit together. The rules that matter most:

- The keyboard hook proc does almost nothing: classify, decide from state it already has, queue, wake. Never block, allocate, log or call `GetAsyncKeyState` in it.
- Anything that changes system state registers an undo with `Crash::AddEmergencyCleanup`. Native Alt+Tab must come back on every exit path.
- No polling and no timers while idle; everything is event-driven.
- The UI renders `StateSnapshot`s and sends commands back. It never calls Win32 on other apps' windows.
- Logic that isn't a raw OS call goes behind an interface and gets unit tests. Unit tests never install hooks or send input; integration tests (suite names containing `Integration`) may, and must clean up.
- Nothing visual is hard-coded: colours, sizes and fonts come from theme tokens, positions from the layout geometry.
- Every user action is a command in the `CommandRegistry`, bound through the keymap.
- Every setting is declared once in `src/AltTabPlus.Settings/CoreSettings.cpp`. After changing a setting or a loader, regenerate the schemas:
  ```powershell
  $env:ATP_UPDATE_SCHEMAS = 1; .\bin\x64\Debug\AltTabPlus.Tests.exe --gtest_filter=SchemasTest.*; Remove-Item Env:ATP_UPDATE_SCHEMAS
  ```
- User-facing text goes through `Tr("id", L"English")`.
- Stay inside the performance budgets ([docs/architecture.md](docs/architecture.md#performance-budgets)); `AltTabPlus_UI.exe --benchmark report.md` measures them.

### Style

- C++20, warning-free at `/W4 /WX`. Format with the `.clang-format` in the repo (clang-format ships with Visual Studio).
- PascalCase types and functions, `m_` members, `g_` globals, `k` constants. Comments say why, not what.
- New `.cpp`/`.h` files go in their `.vcxproj`, alphabetically.

### Pull requests

Contributions are made under the project's [MIT licence](LICENSE). One change per pull request, with tests. Short imperative commit messages (`Add hint keys to the compact layout`). Add a line to the changelog's [Unreleased page](website/changelog/unreleased.mdx) for anything users would notice, and update the docs site's pages (`website/`) when behaviour they describe changes; `npm ci` and `npm run build` in `website/` check that it builds.
