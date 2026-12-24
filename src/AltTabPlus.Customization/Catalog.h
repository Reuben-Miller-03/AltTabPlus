#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Customization/Background.h"
#include "AltTabPlus.Customization/KeymapFile.h"
#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Theme.h"

namespace AltTabPlus::Customization
{
    enum class CatalogKind
    {
        Theme,
        Layout,
        Keymap,
    };

    // Finds themes, layouts and keymaps by name: the built-ins first,
    // then `<userFolder>/themes|layouts|keymaps/<name>.json`, then installed packages
    // (`<userFolder>/packages/<id>/<kind folder>/<name>.json`, packages in id order,
    // the first one with a name wins). A user file can't replace a built-in of the same name (it's
    // ignored with a warning); a user file hides a package's file of the same name. "basedOn" chains are followed
    // up to 8 deep: themes and layouts are merged as JSON, keymaps with MergeKeymaps. Loops
    // and missing bases are reported and that link is skipped. A name that can't be loaded
    // falls back to the default built-in with a warning, so loading always gives something
    // usable. Reads files on every call (no caching); call from the engine thread.
    class Catalog
    {
    public:
        Catalog() = default; // built-ins only
        explicit Catalog(std::filesystem::path userFolder);

        // Built-ins in their shipped order, then user files sorted by name, then package files
        // sorted by name.
        std::vector<std::string> Names(CatalogKind kind) const;
        bool Exists(CatalogKind kind, std::string_view name) const;
        static bool IsBuiltIn(CatalogKind kind, std::string_view name);
        static std::string_view FolderName(CatalogKind kind); // "themes", "layouts", "keymaps"
        static std::string_view KindName(CatalogKind kind);   // "theme", "layout", "keymap"
        // Names become file names, so they're limited to letters, digits, '-', '_' and '.'.
        static bool IsValidName(std::string_view name);

        const std::filesystem::path& UserFolder() const noexcept { return m_userFolder; }
        // `<userFolder>/<kind folder>/<name>.json` (whether or not it exists).
        std::filesystem::path UserFile(CatalogKind kind, std::string_view name) const;
        bool IsUserFile(CatalogKind kind, std::string_view name) const;
        // `<userFolder>/packages`; installed packages are its sub-folders (Package.h).
        std::filesystem::path PackagesFolder() const;
        // The installed package file `name` is read from, when it isn't a built-in or a user file.
        std::optional<std::filesystem::path> PackageFile(CatalogKind kind, std::string_view name) const;
        // Built-ins and package files aren't edited in place: editors save a "-custom" copy.
        bool IsReadOnly(CatalogKind kind, std::string_view name) const;

        // What to call it in the app: the file's "displayName", or its name made readable
        // ("my-theme" -> "My theme").
        std::string DisplayName(CatalogKind kind, std::string_view name) const;

        // The file as written (a built-in's shipped JSON, or the user's file), without following
        // "basedOn".
        std::optional<Json> FileJson(CatalogKind kind, std::string_view name,
                                     std::vector<ValidationIssue>* issues = nullptr) const;
        // The whole "basedOn" chain merged into one self-contained document without "basedOn"
        // (keymaps: the merged bindings). No fallback: nullopt if `name` can't be loaded.
        std::optional<Json> ResolvedJson(CatalogKind kind, std::string_view name,
                                         std::vector<ValidationIssue>* issues = nullptr) const;

        ThemeDocument LoadTheme(std::string_view name, std::vector<ValidationIssue>* issues = nullptr) const;
        // Template components by name: the user's (components/*.json), and installed packages'
        // where the user has none of that name.
        std::map<std::string, Json> Components(std::vector<ValidationIssue>* issues = nullptr) const;
        LayoutDefinition LoadLayout(std::string_view name, std::vector<ValidationIssue>* issues = nullptr) const;
        Input::Keymap LoadKeymap(std::string_view name, std::vector<ValidationIssue>* issues = nullptr) const;

        // Where `name`'s file references are read from (its folder, and its package's folder).
        AssetBase AssetBaseOf(CatalogKind kind, std::string_view name) const;

    private:
        std::optional<Json> ReadFile(CatalogKind kind, std::string_view name,
                                     std::vector<ValidationIssue>& issues) const;
        std::optional<Json> ResolveJson(CatalogKind kind, std::string_view name, std::vector<std::string>& chain,
                                        std::vector<ValidationIssue>& issues) const;
        std::optional<Input::Keymap> ResolveKeymap(std::string_view name, std::vector<std::string>& chain,
                                                   std::vector<ValidationIssue>& issues) const;

        std::vector<std::filesystem::path> PackageFolders() const;
        void LoadComponents(const std::filesystem::path& folder, std::map<std::string, Json>& components,
                            std::vector<ValidationIssue>* issues) const;

        std::filesystem::path m_userFolder;
    };
}
