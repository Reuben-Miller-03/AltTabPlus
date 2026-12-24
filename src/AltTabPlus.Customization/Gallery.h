#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Customization/Package.h"

namespace AltTabPlus::Customization
{
    // The theme and layout gallery: a folder of packages with
    // an index.json, normally in a GitHub repository and read over HTTPS, or a local folder for
    // someone curating one. No account and nothing sent: the app only downloads the index, the
    // previews and the package the user picks, and only when the user opens the gallery.
    //
    //   {
    //     "formatVersion": 1,
    //     "name": "AltTab+ gallery",
    //     "packages": [{
    //       "id": "com.example.dusk", "name": "Dusk", "version": "1.2.0",
    //       "author": "…", "description": "…", "minAppVersion": "1.0.0", "tags": ["dark", "list"],
    //       "file": "packages/com.example.dusk.alttabpack",       relative to index.json
    //       "preview": "previews/com.example.dusk.png",           optional, PNG or JPEG
    //       "size": 48211, "sha256": "…64 hex digits…"            of the .alttabpack
    //     }]
    //   }
    //
    // Everything here is untrusted: file and preview paths can only point inside the index's own
    // folder, the download must match the listed size and SHA-256, and the package then goes
    // through the normal package checks (InspectPackage/InstallPackage) and must carry the id
    // and version the index promised. Pure; any thread.
    inline constexpr int kGalleryFormatVersion             = 1;
    inline constexpr std::uint64_t kMaxGalleryIndexBytes   = 1024 * 1024;
    inline constexpr std::uint64_t kMaxGalleryPreviewBytes = 2 * 1024 * 1024;
    inline constexpr std::uint64_t kMaxGalleryPackageBytes = 100ull * 1024 * 1024; // the zip itself
    inline constexpr std::size_t kMaxGalleryEntries        = 500;
    inline constexpr std::string_view kDefaultGallerySource =
        "https://raw.githubusercontent.com/Reuben-Miller-03/AltTabPlus/master/gallery/index.json";

    // Where the index (or a file next to it) is: an HTTPS address or an absolute local path.
    struct GalleryLocation
    {
        bool local = false;
        std::string host;           // https: "raw.githubusercontent.com"
        std::string path;           // https: "/owner/repo/master/gallery/index.json"
        std::filesystem::path file; // local
        bool operator==(const GalleryLocation&) const = default;
    };

    // "https://host/path" (no port, user name, query or fragment) or an absolute path such as
    // "C:\gallery\index.json". Plain http and anything else: nullopt.
    std::optional<GalleryLocation> ParseGalleryLocation(std::string_view source);
    // `relative` ("packages/x.alttabpack") next to `index`; nullopt unless IsSafeGalleryPath.
    std::optional<GalleryLocation> ResolveGalleryItem(const GalleryLocation& index, std::string_view relative);
    // Forward-slash segments of letters, digits, '.', '-' and '_', none empty, starting with '.'
    // or being "..", at most 200 characters: can't leave the index's folder or name a host.
    bool IsSafeGalleryPath(std::string_view relative) noexcept;
    std::string GalleryLocationText(const GalleryLocation& location);

    struct GalleryEntry
    {
        std::string id, name, version, author, description, minAppVersion;
        std::vector<std::string> tags;
        std::string file;    // relative to the index
        std::string preview; // relative to the index; "" = none
        std::uint64_t size = 0;
        std::string sha256; // lower case
        bool operator==(const GalleryEntry&) const = default;
    };

    struct GalleryIndex
    {
        std::string name;
        std::vector<GalleryEntry> packages;
    };

    // Entries with a problem are left out, each with an issue; a newer format version or
    // something that isn't an index gives an empty index and an error.
    GalleryIndex ParseGalleryIndex(std::string_view json, std::vector<ValidationIssue>* issues);
    Json GalleryIndexToJson(const GalleryIndex& index);

    enum class GalleryState
    {
        Available,       // not installed
        Installed,       // this version is installed
        UpdateAvailable, // an older version is installed
        NewerInstalled,  // a newer version is installed (from a file, say)
        NeedsNewerApp,   // minAppVersion is above this app's version
    };
    struct GalleryStatus
    {
        GalleryState state = GalleryState::Available;
        std::string installedVersion;
    };
    GalleryStatus StatusOf(const GalleryEntry& entry, const std::vector<PackageManifest>& installed,
                           std::string_view appVersion);

    // Every word of `query` appears (ignoring case) in the name, author, description or tags.
    bool GalleryMatches(const GalleryEntry& entry, std::string_view query);

    // "" when a download of `size` bytes with hash `sha256` is the entry's file, else why not.
    std::string CheckGalleryDownload(const GalleryEntry& entry, std::uint64_t size, std::string_view sha256);
    // "" when the inspected package is the one the index listed (same id and version).
    std::string CheckGalleryPackage(const GalleryEntry& entry, const PackagePlan& plan);
}
