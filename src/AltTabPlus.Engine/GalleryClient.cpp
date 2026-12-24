#include "GalleryClient.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <span>

#include "AltTabPlus.Common/Hash.h"
#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Background.h"
#include "Http.h"

namespace AltTabPlus::Engine
{
    namespace Cz = Customization;

    std::optional<std::vector<std::uint8_t>> FetchGalleryFile(const Cz::GalleryLocation& location,
                                                              std::uint64_t maxBytes)
    {
        if (location.local)
        {
            std::error_code error;
            const auto size = std::filesystem::file_size(location.file, error);
            if (error || size > maxBytes)
                return std::nullopt;
            std::ifstream in(location.file, std::ios::binary);
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
            if (!in || !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
                return std::nullopt;
            return bytes;
        }
        auto response = HttpsGet(Common::ToUtf16(location.host), Common::ToUtf16(location.path), maxBytes);
        if (!response.Ok())
        {
            ATP_LOG_INFO("Gallery: {} gave HTTP {}{}", Cz::GalleryLocationText(location), response.status,
                         response.tooBig ? " (too big)" : "");
            return std::nullopt;
        }
        return std::move(response.body);
    }

    GalleryFetch FetchGallery(std::string_view source)
    {
        GalleryFetch fetch;
        const auto location = Cz::ParseGalleryLocation(source);
        if (!location)
        {
            fetch.error = std::format("\"{}\" isn't an https:// address or a full path to an index.json", source);
            return fetch;
        }
        fetch.location   = *location;
        const auto bytes = FetchGalleryFile(*location, Cz::kMaxGalleryIndexBytes);
        if (!bytes)
        {
            fetch.error =
                location->local
                    ? "The gallery's index.json can't be read"
                    : Common::ToUtf8(Common::Tr("gallery.cantBeReached",
                                                L"The gallery can't be reached. Check your internet connection."));
            return fetch;
        }
        const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        fetch.index = Cz::ParseGalleryIndex(text, &fetch.issues);
        for (const auto& issue : fetch.issues)
        {
            if (issue.severity == Settings::ValidationIssue::Severity::Error && issue.path.empty())
                fetch.error = issue.message;
            else if (issue.severity == Settings::ValidationIssue::Severity::Error && issue.path == "/formatVersion")
                fetch.error = issue.message;
            else if (issue.severity == Settings::ValidationIssue::Severity::Error && issue.path == "/packages")
                fetch.error = issue.message;
        }
        fetch.ok = fetch.error.empty();
        ATP_LOG_INFO("Gallery: {} packages from {} ({} left out)", fetch.index.packages.size(),
                     Cz::GalleryLocationText(*location), fetch.issues.size());
        return fetch;
    }

    std::optional<std::vector<std::uint8_t>> FetchGalleryPreview(const Cz::GalleryLocation& index,
                                                                 const Cz::GalleryEntry& entry)
    {
        if (entry.preview.empty())
            return std::nullopt;
        const auto location = Cz::ResolveGalleryItem(index, entry.preview);
        if (!location)
            return std::nullopt;
        auto bytes = FetchGalleryFile(*location, Cz::kMaxGalleryPreviewBytes);
        if (!bytes)
            return std::nullopt;
        const auto type =
            Cz::SniffMedia(std::span<const std::uint8_t>(*bytes).first(std::min<std::size_t>(bytes->size(), 64)));
        if (type != Cz::MediaType::Png && type != Cz::MediaType::Jpeg)
            return std::nullopt;
        return bytes;
    }

    GalleryDownload DownloadGalleryPackage(const Cz::GalleryLocation& index, const Cz::GalleryEntry& entry,
                                           const std::filesystem::path& folder)
    {
        GalleryDownload download;
        const auto location = Cz::ResolveGalleryItem(index, entry.file);
        if (!location)
        {
            download.error = "The gallery lists a file outside its folder";
            return download;
        }
        // One byte over the listed size is enough to know it's wrong.
        const auto bytes = FetchGalleryFile(*location, entry.size + 1);
        if (!bytes)
        {
            download.error = location->local
                                 ? "The package file can't be read"
                                 : Common::ToUtf8(Common::Tr(
                                       "gallery.packageNotDownloaded",
                                       L"The package couldn't be downloaded. Check your internet connection."));
            return download;
        }
        download.error = Cz::CheckGalleryDownload(entry, bytes->size(), Common::Sha256Hex(*bytes));
        if (!download.error.empty())
            return download;

        std::error_code error;
        std::filesystem::create_directories(folder, error);
        // The id is a safe file name (IsValidPackageId: letters, digits, '-' and '.').
        download.file = folder / Common::ToUtf16(entry.id + ".alttabpack");
        std::ofstream out(download.file, std::ios::binary | std::ios::trunc);
        if (!out ||
            !out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size())))
        {
            download.error = "The package couldn't be saved for installing";
            return download;
        }
        download.ok = true;
        return download;
    }
}
