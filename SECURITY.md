# Security

AltTabPlus runs a global keyboard hook, switches and closes other apps' windows, and has optional ways for other programs to talk to it. Security problems matter here, and reports are welcome.

## Reporting a vulnerability

Please **don't open a public issue** for a security problem. Use GitHub's private reporting instead: the repository's **Security** tab → **Report a vulnerability**. Include the AltTabPlus version (first line of the log), your Windows version, what an attacker can do, and the steps to reproduce it.

You'll get an answer within a week. A fix goes into the next release, and the advisory credits you unless you'd rather it didn't.

## Supported versions

Only the latest release gets security fixes. Nothing has been released yet; this applies from the first release on.

## In scope

- The keyboard and mouse hooks: anything that lets keys leak to the wrong window, lets another program drive the switcher, or leaves Windows' Alt+Tab broken after AltTabPlus exits.
- The automation pipe (`AltTabPlus.Cli`, plugins; off by default) and the browser extension's bridge (`AltTabPlus.TabHost`): anything another user, a lower-integrity process or a web page can do through them.
- Packages (`.alttabpack`), themes, layouts, keymaps, rules and settings files: anything a shared file can do beyond changing how the switcher looks and behaves, such as writing outside the settings folder, running code or exhausting memory.
- The gallery and the update check: anything a network attacker or a malicious gallery index can do.
- The browser extension: anything that sends more than tab titles, or sends them anywhere other than AltTabPlus on the same PC.

## Out of scope

- Programs already running as you, or as administrator, controlling AltTabPlus the way they could control any of your apps (for example by sending it input). The automation API is reachable only by programs running as you, by design.
- Window titles appearing in crash dumps you choose to share. See [Privacy](website/docs/help/privacy.mdx).
