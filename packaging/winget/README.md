# winget manifest

Templates for publishing the portable zip to [winget](https://github.com/microsoft/winget-pkgs). They can only be submitted once a release exists on GitHub.

1. Publish the release: tag `v<VERSION>`, attach the files in `dist/`.
2. Copy the three `.yaml` files and replace `{{VERSION}}`, `{{DATE}}` (YYYY-MM-DD) and `{{SHA256}}` (`(Get-FileHash <zip>).Hash`).
3. Check them with `winget validate <folder>` and `winget install --manifest <folder>`.
4. Submit to `microsoft/winget-pkgs` under `manifests/r/Reuben-Miller-03/AltTabPlus/<VERSION>/` (or use `wingetcreate submit`).
