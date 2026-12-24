#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Gallery.h"

namespace AltTabPlus::Engine
{
    // Reads the gallery (Customization/Gallery.h) from its HTTPS address or local folder.
    // Everything blocks for up to a few seconds per request: call it from the thread pool, never
    // from the UI, engine or input threads. Nothing is fetched unless one of these is called,
    // and the settings window calls them only when the user opens the gallery or asks.
    struct GalleryFetch
    {
        bool ok = false;
        std::string error; // why the index couldn't be read
        Customization::GalleryLocation location;
        Customization::GalleryIndex index;
        std::vector<Settings::ValidationIssue> issues; // entries left out, and why
    };
    GalleryFetch FetchGallery(std::string_view source);

    // A file next to the index, at most `maxBytes`; nullopt when it can't be read.
    std::optional<std::vector<std::uint8_t>> FetchGalleryFile(const Customization::GalleryLocation& location,
                                                              std::uint64_t maxBytes);

    // The entry's preview as PNG or JPEG bytes (checked by content); nullopt when there's none.
    std::optional<std::vector<std::uint8_t>> FetchGalleryPreview(const Customization::GalleryLocation& index,
                                                                 const Customization::GalleryEntry& entry);

    struct GalleryDownload
    {
        bool ok = false;
        std::string error;
        std::filesystem::path file; // in `folder`; the caller deletes it when done
    };
    // Downloads the entry's package into `folder` and checks its size and SHA-256 against the
    // index. The package's own checks (InspectPackage) are still to come.
    GalleryDownload DownloadGalleryPackage(const Customization::GalleryLocation& index,
                                           const Customization::GalleryEntry& entry,
                                           const std::filesystem::path& folder);
}
