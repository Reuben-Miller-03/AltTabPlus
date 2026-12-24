#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Customization/Catalog.h"

namespace AltTabPlus::Customization
{
    // Packages: one ".alttabpack" zip holding themes, layouts, keymaps and
    // template components plus the pictures and videos they use, to share a look with someone
    // else. Layout of the archive (and of the installed folder <settings>/packages/<id>/):
    //
    //   package.json                  the manifest (PackageManifest)
    //   themes/<name>.json, layouts/<name>.json, keymaps/<name>.json, components/<name>.json
    //   assets/...                    pictures and videos, referenced from files as "asset:<path>"
    //
    // Packages are untrusted input: everything is checked before anything is written (archive
    // structure and caps, manifest, every file with its loader, every asset by content), and an
    // install never writes outside its own folder. Installed files are read-only: the catalog
    // finds them after the built-ins and the user's own files, and editing one saves a "-custom"
    // copy in the user folder. File-system work only; any thread (the UI runs it off its thread).
    inline constexpr int kPackageFormatVersion           = 1;
    inline constexpr std::wstring_view kPackageExtension = L".alttabpack";
    inline constexpr std::uint64_t kMaxPackageBytes      = 200ull * 1024 * 1024; // unpacked
    inline constexpr std::size_t kMaxPackageFiles        = 1000;
    inline constexpr std::uint64_t kMaxPackageJsonBytes  = 1024 * 1024; // each JSON file

    // A theme and a layout shown together as one "look" (first-run window, gallery).
    struct PackagePair
    {
        std::string name;
        std::string theme;
        std::string layout;
        bool operator==(const PackagePair&) const = default;
    };

    struct PackageManifest
    {
        int formatVersion = kPackageFormatVersion;
        std::string id;      // reverse-domain style: "com.example.dusk"
        std::string name;    // shown to people
        std::string version; // SemVer: "1.2.0"
        std::string author;
        std::string description;
        std::string minAppVersion; // "" = any
        std::vector<std::string> themes, layouts, keymaps, components;
        std::vector<PackagePair> pairs;
        bool operator==(const PackageManifest&) const = default;
    };

    // Lower-case letters, digits and '-' in two or more dot-separated parts, at most 100
    // characters. Also the installed folder's name, so it can't hold anything path-like.
    bool IsValidPackageId(std::string_view id) noexcept;
    // Compares "major.minor.patch[-pre]" versions: negative, 0 or positive like strcmp; nullopt
    // when either isn't one. A pre-release sorts before its release.
    std::optional<int> CompareVersions(std::string_view a, std::string_view b);

    PackageManifest ParsePackageManifest(const Json& json, std::vector<ValidationIssue>* issues);
    Json PackageManifestToJson(const PackageManifest& manifest);
    Json PackageJsonSchema();

    struct PackageItem
    {
        std::string kind; // "theme", "layout", "keymap", "component"
        std::string name;
        std::string note; // e.g. "your own theme with this name is used instead"
    };

    // What installing a package would do, and everything wrong with it. Errors block the install.
    struct PackagePlan
    {
        std::filesystem::path source;
        PackageManifest manifest;
        std::vector<PackageItem> items;
        std::size_t assetCount   = 0;
        std::uint64_t assetBytes = 0;
        std::string installedVersion; // "" when it isn't installed
        std::vector<ValidationIssue> issues;

        bool CanInstall() const noexcept;
        std::string FirstError() const;
    };

    PackagePlan InspectPackage(const std::filesystem::path& file, const Catalog& catalog, std::string_view appVersion);

    struct PackageResult
    {
        bool ok = false;
        std::string error;
        PackagePlan plan;
    };

    // Checks the package again (InspectPackage), unpacks it into a temporary folder next to the
    // installed packages and swaps it in, so a failed or interrupted install leaves the previous
    // version (or nothing) in place. The same id with a higher (or equal) version replaces it.
    PackageResult InstallPackage(const std::filesystem::path& file, const Catalog& catalog,
                                 std::string_view appVersion);
    bool UninstallPackage(const Catalog& catalog, std::string_view id, std::string* error = nullptr);

    struct InstalledPackage
    {
        PackageManifest manifest;
        std::filesystem::path folder;
    };
    std::vector<InstalledPackage> InstalledPackages(const Catalog& catalog);

    // Writes a package of the catalog's themes, layouts and keymaps named in `manifest`. Each is
    // made self-contained like a single-file export (its "basedOn" chain folded unless it's a
    // built-in), the template components its layouts use are added (manifest.components is
    // filled in), and every picture or video it refers to is copied into assets/ with the
    // reference rewritten to "asset:<file>".
    bool ExportPackage(const Catalog& catalog, PackageManifest manifest, const std::filesystem::path& destination,
                       std::string* error = nullptr, std::vector<ValidationIssue>* warnings = nullptr);
}
