# AltTab+ gallery

Themes and layouts anyone can install from Settings > Gallery. The app reads `index.json` from
this folder (on GitHub, through `raw.githubusercontent.com`), shows each package with its
preview, and installs the one you pick through the same checks as a package file: the download
must match the size and SHA-256 listed here, and the package must pass every install check.

| Folder | What's in it |
|---|---|
| `sources/<id>/` | What a look is made of: `package.json`, `themes/`, `layouts/` (and `keymaps/`, `components/`), and an optional `gallery.json` with `{"tags": [...]}`. Edit these. |
| `packages/` | The built `.alttabpack` files. Generated. |
| `previews/` | A picture of each look over the app's sample windows. Generated. |
| `index.json` | The list the app reads. Generated. |

## Adding or updating a look

1. Make the look in AltTab+ and test it (the theme and layout editors, or the layout designer).
2. Copy its files into `sources/<id>/`, where `<id>` is the package id (`com.example.dusk`), and
   write `package.json` (see [Packages](../website/docs/reference/file-formats/packages.mdx)). Raise `version` for an
   update; installed copies update when the version is higher.
3. With a Debug build, check that it packs: `.\bin\x64\Debug\AltTabPlus.Tests.exe --pack gallery\sources\<id> out.alttabpack`.
   It stops on any problem the install checks find.
4. Open a pull request with the source folder. The maintainer builds the package, preview and index.

The index format and its limits are in [the gallery's file format](../website/docs/reference/file-formats/the-gallery.mdx).
To try a gallery before publishing it, set Settings > Advanced > **Gallery address** to the full
path of its `index.json`.