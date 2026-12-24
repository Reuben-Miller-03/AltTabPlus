#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace AltTabPlus::Common
{
    // Minimal zip archives: stored entries, or deflated ones (zlib) when an entry asks for it.
    // Used for the diagnostic report and packages (read them back with ZipArchive, which is
    // hardened for untrusted files). Readable by Windows' "Extract all" and every unzip tool. File-system work only;
    // any thread.
    struct ZipEntry
    {
        std::string name; // forward slashes, e.g. "logs/AltTabPlus.log"
        std::vector<std::uint8_t> data;
        bool compress = false; // deflate it (when that makes it smaller); ReadZip can't read those, ZipArchive can
    };

    bool WriteZip(const std::filesystem::path& destination, const std::vector<ZipEntry>& entries,
                  std::string* error = nullptr);

    // Reads an archive written by WriteZip (stored entries only). Empty on any problem.
    std::optional<std::vector<ZipEntry>> ReadZip(const std::filesystem::path& source);

    std::uint32_t Crc32(const std::uint8_t* data, std::size_t size) noexcept;
}
