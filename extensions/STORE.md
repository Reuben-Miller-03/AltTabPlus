# Store listings

What to paste into the extension stores. The packages and the upload itself are the
owner's.

## Browser extension (Chrome Web Store, Edge Add-ons, Firefox AMO)

**Name:** AltTab+ tabs

**Summary:** Lets AltTab+ (the Windows window switcher) list and switch to this browser's tabs.

**Description:**

> Shows this browser's tabs in AltTab+, a window switcher for Windows 11, so you can press Alt+Tab, type
> part of a tab's title and go straight to it.
>
> You need the AltTab+ app for Windows (https://github.com/Reuben-Miller-03/AltTabPlus). On its own the
> extension does nothing. In AltTab+, turn on Settings > Search & tabs > Apps > "Browsers and VS Code with the
> AltTab+ extension".
>
> Everything stays on your PC: the extension talks only to the AltTab+ app and never to the internet.
> Private windows are left out.

**Category:** Productivity / Workflow

**Single purpose:** Give the AltTab+ desktop app the list of open tabs, and select or close a tab when the
user picks it there.

**Why each permission:**

| Permission | Why |
|---|---|
| `nativeMessaging` | To talk to the AltTab+ app on the same PC. It's the only thing the extension connects to. |
| `tabs` | To read tab titles for the list. Addresses are read for the site's icon, and sent to the app only when the user turns on "Workspaces remember browser tabs". |
| `favicon` (Chromium) | To show each tab's site icon in the switcher, from the browser's own cache. |

**Data use:** tab titles, site icons and (opt-in) addresses are passed to the user's own AltTab+ app on the
same PC. Nothing is sent to the developer or anyone else, sold, or used for anything else. No remote code.

**Privacy policy:** the "browser and VS Code extensions" part of `website/docs/help/privacy.mdx`, at its
published address.

**Notes for reviewers:** the extension stays idle without the Windows app. To see it work, install the app,
turn on the setting above and press Alt+Tab.

## VS Code extension (Marketplace, Open VSX)

The listing is `extensions/vscode/README.md`; the name and description come from its `package.json`.
Upload the `.vsix`, or `npx @vscode/vsce publish --packagePath <file>`. The `publisher` in `package.json`
has to be a publisher you own.
