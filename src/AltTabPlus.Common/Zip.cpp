#include "Zip.h"

#include <array>
#include <fstream>
#include <iterator>

#include <zlib.h>

namespace AltTabPlus::Common
{
    namespace
    {
        std::array<std::uint32_t, 256> MakeCrcTable()
        {
            std::array<std::uint32_t, 256> table{};
            for (std::uint32_t i = 0; i < 256; ++i)
            {
                std::uint32_t c = i;
                for (int k = 0; k < 8; ++k)
                    c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                table[i] = c;
            }
            return table;
        }

        void Put16(std::vector<std::uint8_t>& out, std::uint32_t value)
        {
            out.push_back(static_cast<std::uint8_t>(value & 0xFF));
            out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
        }

        void Put32(std::vector<std::uint8_t>& out, std::uint32_t value)
        {
            Put16(out, value & 0xFFFF);
            Put16(out, value >> 16);
        }

        std::uint32_t Get16(const std::vector<std::uint8_t>& in, std::size_t at)
        {
            return at + 2 <= in.size() ? static_cast<std::uint32_t>(in[at] | (in[at + 1] << 8)) : 0;
        }

        std::uint32_t Get32(const std::vector<std::uint8_t>& in, std::size_t at)
        {
            return Get16(in, at) | (Get16(in, at + 2) << 16);
        }

        constexpr std::uint32_t kLocalHeader   = 0x04034b50;
        constexpr std::uint32_t kCentralHeader = 0x02014b50;
        constexpr std::uint32_t kEndOfCentral  = 0x06054b50;
        constexpr std::uint32_t kUtf8Names     = 1u << 11;                    // general purpose flag: names are UTF-8
        constexpr std::uint32_t kDosDate       = (46u << 9) | (1u << 5) | 1u; // 2026-01-01 (times aren't kept)
    }

    std::uint32_t Crc32(const std::uint8_t* data, std::size_t size) noexcept
    {
        static const auto table = MakeCrcTable();
        std::uint32_t crc       = 0xFFFFFFFFu;
        for (std::size_t i = 0; i < size; ++i)
            crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
        return crc ^ 0xFFFFFFFFu;
    }

    bool WriteZip(const std::filesystem::path& destination, const std::vector<ZipEntry>& entries, std::string* error)
    {
        std::vector<std::uint8_t> out;
        std::vector<std::uint8_t> central;
        for (const auto& entry : entries)
        {
            if (entry.data.size() > 0xFFFFFFF0u || entry.name.size() > 0xFFFF)
            {
                if (error)
                    *error = "file too big for a zip without zip64: " + entry.name;
                return false;
            }
            const auto offset = static_cast<std::uint32_t>(out.size());
            const auto crc    = Crc32(entry.data.data(), entry.data.size());
            const auto size   = static_cast<std::uint32_t>(entry.data.size());
            const auto name   = static_cast<std::uint32_t>(entry.name.size());
            // Deflated when asked and it actually saves space (pictures and videos don't shrink).
            std::vector<std::uint8_t> packed;
            std::uint32_t method = 0;
            if (entry.compress && !entry.data.empty())
            {
                z_stream z{};
                if (deflateInit2(&z, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK)
                {
                    packed.resize(deflateBound(&z, static_cast<uLong>(entry.data.size())));
                    z.next_in   = const_cast<Bytef*>(entry.data.data());
                    z.avail_in  = static_cast<uInt>(entry.data.size());
                    z.next_out  = packed.data();
                    z.avail_out = static_cast<uInt>(packed.size());
                    if (deflate(&z, Z_FINISH) == Z_STREAM_END && z.total_out < entry.data.size())
                    {
                        packed.resize(z.total_out);
                        method = 8;
                    }
                    deflateEnd(&z);
                }
            }
            const auto& body  = method == 8 ? packed : entry.data;
            const auto stored = static_cast<std::uint32_t>(body.size());

            Put32(out, kLocalHeader);
            Put16(out, 20);         // version needed
            Put16(out, kUtf8Names); // flags
            Put16(out, method);
            Put16(out, 0); // time
            Put16(out, kDosDate);
            Put32(out, crc);
            Put32(out, stored);
            Put32(out, size);
            Put16(out, name);
            Put16(out, 0); // extra
            out.insert(out.end(), entry.name.begin(), entry.name.end());
            out.insert(out.end(), body.begin(), body.end());

            Put32(central, kCentralHeader);
            Put16(central, 20); // made by
            Put16(central, 20); // needed
            Put16(central, kUtf8Names);
            Put16(central, method);
            Put16(central, 0);
            Put16(central, kDosDate);
            Put32(central, crc);
            Put32(central, stored);
            Put32(central, size);
            Put16(central, name);
            Put16(central, 0); // extra
            Put16(central, 0); // comment
            Put16(central, 0); // disk
            Put16(central, 0); // internal attributes
            Put32(central, 0); // external attributes
            Put32(central, offset);
            central.insert(central.end(), entry.name.begin(), entry.name.end());
        }
        const auto centralOffset = static_cast<std::uint32_t>(out.size());
        out.insert(out.end(), central.begin(), central.end());
        Put32(out, kEndOfCentral);
        Put16(out, 0);
        Put16(out, 0);
        Put16(out, static_cast<std::uint32_t>(entries.size()));
        Put16(out, static_cast<std::uint32_t>(entries.size()));
        Put32(out, static_cast<std::uint32_t>(central.size()));
        Put32(out, centralOffset);
        Put16(out, 0); // comment

        std::ofstream file(destination, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        if (!file)
        {
            if (error)
                *error = "couldn't write " + destination.string();
            return false;
        }
        return true;
    }

    std::optional<std::vector<ZipEntry>> ReadZip(const std::filesystem::path& source)
    {
        std::ifstream file(source, std::ios::binary);
        if (!file)
            return std::nullopt;
        const std::vector<std::uint8_t> in((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (in.size() < 22)
            return std::nullopt;
        // The end record is the last 22 bytes when there's no comment (WriteZip writes none).
        const std::size_t end = in.size() - 22;
        if (Get32(in, end) != kEndOfCentral)
            return std::nullopt;
        const auto count = Get16(in, end + 10);
        std::size_t at   = Get32(in, end + 16);
        std::vector<ZipEntry> entries;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (Get32(in, at) != kCentralHeader || Get16(in, at + 10) != 0)
                return std::nullopt; // not a stored entry
            const auto size       = Get32(in, at + 20);
            const auto nameSize   = Get16(in, at + 28);
            const auto extra      = Get16(in, at + 30);
            const auto comment    = Get16(in, at + 32);
            const auto local      = Get32(in, at + 42);
            const auto crc        = Get32(in, at + 16);
            const std::size_t at2 = at + 46;
            if (at2 + nameSize > in.size())
                return std::nullopt;
            ZipEntry entry;
            entry.name.assign(in.begin() + static_cast<std::ptrdiff_t>(at2),
                              in.begin() + static_cast<std::ptrdiff_t>(at2 + nameSize));
            const std::size_t data =
                static_cast<std::size_t>(local) + 30 + Get16(in, local + 26) + Get16(in, local + 28);
            if (data + size > in.size())
                return std::nullopt;
            entry.data.assign(in.begin() + static_cast<std::ptrdiff_t>(data),
                              in.begin() + static_cast<std::ptrdiff_t>(data + size));
            if (Crc32(entry.data.data(), entry.data.size()) != crc)
                return std::nullopt;
            entries.push_back(std::move(entry));
            at = at2 + nameSize + extra + comment;
        }
        return entries;
    }
}
