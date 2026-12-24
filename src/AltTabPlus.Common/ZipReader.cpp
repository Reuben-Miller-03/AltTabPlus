#include "ZipReader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <fstream>
#include <set>

#include <zlib.h>

#include "Zip.h"

namespace AltTabPlus::Common
{
    namespace
    {
        constexpr std::uint32_t kLocalHeader   = 0x04034b50;
        constexpr std::uint32_t kCentralHeader = 0x02014b50;
        constexpr std::uint32_t kEndOfCentral  = 0x06054b50;
        constexpr std::size_t kEndRecordSize   = 22;
        constexpr std::size_t kMaxComment      = 0xFFFF;

        std::uint32_t Get16(const std::uint8_t* p)
        {
            return static_cast<std::uint32_t>(p[0] | (p[1] << 8));
        }

        std::uint32_t Get32(const std::uint8_t* p)
        {
            return Get16(p) | (Get16(p + 2) << 16);
        }

        bool Fail(std::string* error, std::string message)
        {
            if (error)
                *error = std::move(message);
            return false;
        }

        bool ReadAt(std::ifstream& in, std::uint64_t offset, std::uint8_t* out, std::size_t size)
        {
            in.clear();
            in.seekg(static_cast<std::streamoff>(offset));
            in.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(size));
            return static_cast<std::size_t>(in.gcount()) == size;
        }

        std::string Lower(std::string_view text)
        {
            std::string out(text);
            for (auto& c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        bool ReservedDeviceName(std::string_view segment)
        {
            // "con", "con.txt", "com1.json" … all open the device on Windows.
            const std::string stem                                  = Lower(segment.substr(0, segment.find('.')));
            static constexpr std::array<std::string_view, 4> kPlain = {"con", "prn", "aux", "nul"};
            if (std::find(kPlain.begin(), kPlain.end(), stem) != kPlain.end())
                return true;
            return stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '0' &&
                   stem[3] <= '9';
        }
    }

    bool IsSafeArchiveName(std::string_view name) noexcept
    {
        if (name.empty() || name.size() > 255 || name.front() == '/')
            return false;
        std::string_view rest = name;
        if (rest.back() == '/')
            rest.remove_suffix(1); // a directory
        while (true)
        {
            const auto slash           = rest.find('/');
            const std::string_view seg = rest.substr(0, slash);
            if (seg.empty() || seg == "." || seg == ".." || seg.back() == '.' || seg.back() == ' ')
                return false;
            for (const char c : seg)
            {
                const auto u = static_cast<unsigned char>(c);
                if (u < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
                    c == '|')
                    return false;
            }
            if (ReservedDeviceName(seg))
                return false;
            if (slash == std::string_view::npos)
                return true;
            rest = rest.substr(slash + 1);
        }
    }

    std::optional<ZipArchive> ZipArchive::Open(const std::filesystem::path& file, const ZipLimits& limits,
                                               std::string* error)
    {
        const auto fail = [&](std::string message) -> std::optional<ZipArchive>
        {
            Fail(error, std::move(message));
            return std::nullopt;
        };
        std::error_code ec;
        const auto fileSize = std::filesystem::file_size(file, ec);
        if (ec)
            return fail("The file couldn't be read");
        if (fileSize < kEndRecordSize)
            return fail("This isn't a zip file");
        std::ifstream in(file, std::ios::binary);
        if (!in)
            return fail("The file couldn't be opened");

        // The end-of-central-directory record is in the last 22 + 65535 bytes.
        const std::size_t tail =
            static_cast<std::size_t>(std::min<std::uint64_t>(fileSize, kEndRecordSize + kMaxComment));
        std::vector<std::uint8_t> end(tail);
        if (!ReadAt(in, fileSize - tail, end.data(), tail))
            return fail("The file couldn't be read");
        std::size_t at = std::string::npos;
        for (std::size_t i = tail - kEndRecordSize + 1; i-- > 0;)
        {
            if (Get32(&end[i]) == kEndOfCentral)
            {
                at = i;
                break;
            }
        }
        if (at == std::string::npos)
            return fail("This isn't a zip file");
        const std::uint8_t* e        = &end[at];
        const std::uint32_t disk     = Get16(e + 4);
        const std::uint32_t cdDisk   = Get16(e + 6);
        const std::uint32_t here     = Get16(e + 8);
        const std::uint32_t count    = Get16(e + 10);
        const std::uint32_t cdSize   = Get32(e + 12);
        const std::uint32_t cdOffset = Get32(e + 16);
        if (disk != 0 || cdDisk != 0 || here != count)
            return fail("Split zip archives aren't supported");
        if (count == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOffset == 0xFFFFFFFFu)
            return fail("The archive is too big (zip64 isn't supported)");
        if (count > limits.maxEntries)
            return fail(std::format("The archive has {} files; at most {} are allowed", count, limits.maxEntries));
        const std::uint64_t endOffset = fileSize - tail + at;
        if (std::uint64_t{cdOffset} + cdSize > endOffset)
            return fail("The archive is damaged (its directory is out of place)");

        std::vector<std::uint8_t> cd(cdSize);
        if (cdSize > 0 && !ReadAt(in, cdOffset, cd.data(), cdSize))
            return fail("The archive is damaged");

        ZipArchive archive;
        archive.m_file     = file;
        archive.m_fileSize = fileSize;
        std::set<std::string> seen;
        std::size_t p = 0;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (p + 46 > cd.size() || Get32(&cd[p]) != kCentralHeader)
                return fail("The archive is damaged (bad directory entry)");
            const std::uint8_t* h        = &cd[p];
            const std::uint32_t madeBy   = Get16(h + 4);
            const std::uint32_t flags    = Get16(h + 8);
            const std::uint32_t method   = Get16(h + 10);
            const std::uint32_t crc      = Get32(h + 16);
            const std::uint32_t csize    = Get32(h + 20);
            const std::uint32_t usize    = Get32(h + 24);
            const std::uint32_t nameLen  = Get16(h + 28);
            const std::uint32_t extraLen = Get16(h + 30);
            const std::uint32_t noteLen  = Get16(h + 32);
            const std::uint32_t external = Get32(h + 38);
            const std::uint32_t offset   = Get32(h + 42);
            if (p + 46 + nameLen + extraLen + noteLen > cd.size())
                return fail("The archive is damaged (bad directory entry)");
            ZipItem item;
            item.name.assign(reinterpret_cast<const char*>(h + 46), nameLen);
            p += 46 + nameLen + extraLen + noteLen;

            if (!IsSafeArchiveName(item.name))
                return fail(std::format("The archive contains an unsafe file name: \"{}\"", item.name));
            if (flags & 1u)
                return fail("Encrypted archives aren't supported");
            if (method != 0 && method != 8)
                return fail(std::format("\"{}\" uses a compression method that isn't supported", item.name));
            if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || offset == 0xFFFFFFFFu)
                return fail("The archive is too big (zip64 isn't supported)");
            // Unix symbolic links (made on Unix, file type 0120000).
            if ((madeBy >> 8) == 3 && ((external >> 16) & 0170000u) == 0120000u)
                return fail(std::format("\"{}\" is a link; links aren't allowed", item.name));
            if (!seen.insert(Lower(item.name)).second)
                return fail(std::format("\"{}\" is in the archive twice", item.name));
            item.directory      = item.name.back() == '/';
            item.method         = static_cast<std::uint16_t>(method);
            item.crc            = crc;
            item.size           = usize;
            item.compressedSize = csize;
            item.localOffset    = offset;
            if (item.directory)
            {
                if (usize != 0)
                    return fail(std::format("\"{}\" is a folder with data", item.name));
                archive.m_items.push_back(std::move(item));
                continue;
            }
            if (usize > limits.maxEntryBytes)
                return fail(std::format("\"{}\" is {} MB; files can be at most {} MB", item.name, usize / (1024 * 1024),
                                        limits.maxEntryBytes / (1024 * 1024)));
            if (method == 0 && csize != usize)
                return fail(std::format("\"{}\" has inconsistent sizes", item.name));
            if (method == 8 && usize > std::max<std::uint64_t>(csize, 1) * limits.maxRatio)
                return fail(std::format("\"{}\" expands {}×; that looks like a zip bomb", item.name,
                                        usize / std::max<std::uint64_t>(csize, 1)));
            if (std::uint64_t{offset} + 30 + csize > cdOffset)
                return fail("The archive is damaged (a file is out of place)");
            archive.m_total += usize;
            if (archive.m_total > limits.maxTotalBytes)
                return fail(
                    std::format("The archive unpacks to more than {} MB", limits.maxTotalBytes / (1024 * 1024)));
            archive.m_items.push_back(std::move(item));
        }
        return archive;
    }

    const ZipItem* ZipArchive::Find(std::string_view name) const noexcept
    {
        for (const auto& item : m_items)
            if (item.name == name)
                return &item;
        return nullptr;
    }

    std::optional<std::vector<std::uint8_t>> ZipArchive::Read(const ZipItem& item, std::string* error) const
    {
        const auto fail = [&](std::string message) -> std::optional<std::vector<std::uint8_t>>
        {
            Fail(error, std::format("\"{}\": {}", item.name, message));
            return std::nullopt;
        };
        if (item.directory)
            return std::vector<std::uint8_t>{};
        std::ifstream in(m_file, std::ios::binary);
        std::uint8_t local[30];
        if (!in || !ReadAt(in, item.localOffset, local, sizeof(local)) || Get32(local) != kLocalHeader)
            return fail("the archive is damaged (bad file header)");
        if (Get16(local + 6) & 1u)
            return fail("encrypted files aren't supported");
        const std::uint64_t dataAt = item.localOffset + 30 + Get16(local + 26) + Get16(local + 28);
        if (dataAt + item.compressedSize > m_fileSize)
            return fail("the archive is damaged (the file runs past its end)");

        std::vector<std::uint8_t> packed(static_cast<std::size_t>(item.compressedSize));
        if (!packed.empty() && !ReadAt(in, dataAt, packed.data(), packed.size()))
            return fail("couldn't be read");
        std::vector<std::uint8_t> out;
        if (item.method == 0)
        {
            out = std::move(packed);
        }
        else
        {
            // Inflate into exactly the declared size; more output than declared is an error,
            // so a lying header can't make us allocate or write more than the limits allowed.
            out.resize(static_cast<std::size_t>(item.size));
            z_stream z{};
            if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
                return fail("couldn't be decompressed");
            z.next_in   = packed.data();
            z.avail_in  = static_cast<uInt>(packed.size());
            z.next_out  = out.data();
            z.avail_out = static_cast<uInt>(out.size());
            int status  = inflate(&z, Z_FINISH);
            if (status == Z_BUF_ERROR && z.avail_out == 0)
            {
                // Output full: is there more? One spare byte tells.
                std::uint8_t spare = 0;
                z.next_out         = &spare;
                z.avail_out        = 1;
                status             = inflate(&z, Z_FINISH);
                if (z.avail_out == 0)
                    status = Z_DATA_ERROR;
            }
            const auto produced = z.total_out;
            inflateEnd(&z);
            if (status != Z_STREAM_END || produced != item.size)
                return fail("is damaged or bigger than it says");
        }
        if (out.size() != item.size || Crc32(out.data(), out.size()) != item.crc)
            return fail("is damaged (checksum mismatch)");
        return out;
    }
}
