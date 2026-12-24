#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::Common
{
    // Caps that keep a hostile archive from exhausting memory or disk:
    // a zip bomb, a million tiny entries, a lie about sizes.
    struct ZipLimits
    {
        std::size_t maxEntries      = 1000;
        std::uint64_t maxEntryBytes = 64ull * 1024 * 1024;  // one file, uncompressed
        std::uint64_t maxTotalBytes = 256ull * 1024 * 1024; // every file, uncompressed
        std::uint64_t maxRatio      = 200;                  // uncompressed ÷ compressed, deflated entries
    };

    struct ZipItem
    {
        std::string name;                 // as stored: forward slashes, checked with IsSafeArchiveName
        std::uint64_t size           = 0; // uncompressed
        std::uint64_t compressedSize = 0;
        std::uint16_t method         = 0; // 0 stored, 8 deflated
        std::uint32_t crc            = 0;
        std::uint64_t localOffset    = 0;
        bool directory               = false;
    };

    // A name that can't escape the folder it's extracted into or mean something special to
    // Windows: relative, forward slashes only, no "." or ".." segments, no drive letters or
    // colons (alternate streams), no control characters, no reserved device names (CON, NUL,
    // COM1, …), no segment ending in a dot or space.
    bool IsSafeArchiveName(std::string_view name) noexcept;

    // Reads zip archives from untrusted sources: stored and deflated entries (zlib), no zip64, no
    // encryption, no symbolic links, no duplicate names (case-insensitively). Everything is
    // checked when the archive opens (central directory) and again when an entry is read (local
    // header, real decompressed size, CRC). File-system work only; any thread; one reader per
    // thread.
    class ZipArchive
    {
    public:
        static std::optional<ZipArchive> Open(const std::filesystem::path& file, const ZipLimits& limits = {},
                                              std::string* error = nullptr);

        const std::vector<ZipItem>& Items() const noexcept { return m_items; }
        const ZipItem* Find(std::string_view name) const noexcept;
        std::uint64_t TotalSize() const noexcept { return m_total; }

        // The entry's bytes, checked against its declared size and CRC.
        std::optional<std::vector<std::uint8_t>> Read(const ZipItem& item, std::string* error = nullptr) const;

    private:
        std::filesystem::path m_file;
        std::uint64_t m_fileSize = 0;
        std::vector<ZipItem> m_items;
        std::uint64_t m_total = 0;
    };
}
