#include "Payload.h"

#include <Windows.h>

#include <bcrypt.h>
#include <compressapi.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>

#pragma comment(lib, "cabinet.lib")
#pragma comment(lib, "bcrypt.lib")

namespace AltTabPlus::Setup
{
    namespace
    {
        constexpr std::array<char, 8> kMagic{'A', 'T', 'P', 'S', 'E', 'T', '0', '1'};
        constexpr std::uint64_t kMaxUnpacked = 1024ull * 1024 * 1024;
        using Hash                           = std::array<std::uint8_t, 32>;

        struct Header
        {
            std::array<char, 8> magic = kMagic;
            std::uint64_t size        = 0; // unpacked
            Hash hash{};                   // of the unpacked bytes
        };

        std::optional<Hash> Sha256(std::span<const std::uint8_t> data)
        {
            Hash hash{};
            if (data.size() > MAXDWORD ||
                BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(data.data()),
                           static_cast<ULONG>(data.size()), hash.data(), static_cast<ULONG>(hash.size())) != 0)
                return std::nullopt;
            return hash;
        }

        template <typename T> void Append(std::vector<std::uint8_t>& out, T value)
        {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
            out.insert(out.end(), bytes, bytes + sizeof(value));
        }

        // Reads forward, never past the end.
        struct Reader
        {
            std::span<const std::uint8_t> left;

            template <typename T> bool Read(T& value)
            {
                if (left.size() < sizeof(value))
                    return false;
                std::memcpy(&value, left.data(), sizeof(value));
                left = left.subspan(sizeof(value));
                return true;
            }
            bool Take(std::uint64_t size, std::span<const std::uint8_t>& part)
            {
                if (size > left.size())
                    return false;
                part = left.first(static_cast<std::size_t>(size));
                left = left.subspan(static_cast<std::size_t>(size));
                return true;
            }
        };
    }

    bool IsSafeRelativePath(const std::filesystem::path& path)
    {
        if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
            return false;
        return std::none_of(path.begin(), path.end(),
                            [](const std::filesystem::path& part)
                            {
                                const auto text = part.wstring();
                                return text.empty() || text == L"." || text == L".." ||
                                       text.find(L':') != std::wstring::npos || text.back() == L'.' ||
                                       text.back() == L' ';
                            });
    }

    std::vector<std::uint8_t> PackPayload(const Payload& files)
    {
        std::vector<std::uint8_t> raw;
        Append(raw, static_cast<std::uint32_t>(files.size()));
        for (const auto& file : files)
        {
            const auto name = file.name.generic_u8string();
            Append(raw, static_cast<std::uint32_t>(name.size()));
            raw.insert(raw.end(), name.begin(), name.end());
            Append(raw, static_cast<std::uint64_t>(file.data.size()));
            raw.insert(raw.end(), file.data.begin(), file.data.end());
        }
        Header header;
        header.size     = raw.size();
        const auto hash = Sha256(raw);
        COMPRESSOR_HANDLE compressor{};
        if (!hash || !CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &compressor))
            return {};
        header.hash = *hash;
        SIZE_T size = 0;
        Compress(compressor, raw.data(), raw.size(), nullptr, 0, &size); // asks for the size
        std::vector<std::uint8_t> packed(sizeof(header) + size);
        std::memcpy(packed.data(), &header, sizeof(header));
        const bool ok =
            size && Compress(compressor, raw.data(), raw.size(), packed.data() + sizeof(header), size, &size);
        CloseCompressor(compressor);
        packed.resize(ok ? sizeof(header) + size : 0);
        return packed;
    }

    std::optional<Payload> UnpackPayload(std::span<const std::uint8_t> packed)
    {
        Header header;
        Reader outer{packed};
        if (!outer.Read(header) || header.magic != kMagic || header.size > kMaxUnpacked)
            return std::nullopt;
        std::vector<std::uint8_t> raw(static_cast<std::size_t>(header.size));
        DECOMPRESSOR_HANDLE decompressor{};
        if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &decompressor))
            return std::nullopt;
        SIZE_T size   = 0;
        const bool ok = Decompress(decompressor, const_cast<std::uint8_t*>(outer.left.data()), outer.left.size(),
                                   raw.data(), raw.size(), &size) != FALSE;
        CloseDecompressor(decompressor);
        if (!ok || size != raw.size() || Sha256(raw) != header.hash)
            return std::nullopt;

        Reader reader{raw};
        std::uint32_t count = 0;
        if (!reader.Read(count))
            return std::nullopt;
        Payload files;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            std::uint32_t nameSize = 0;
            std::uint64_t dataSize = 0;
            std::span<const std::uint8_t> name, data;
            if (!reader.Read(nameSize) || !reader.Take(nameSize, name) || !reader.Read(dataSize) ||
                !reader.Take(dataSize, data))
                return std::nullopt;
            PayloadFile file;
            file.name = std::filesystem::path(std::u8string(name.begin(), name.end())).make_preferred();
            if (!IsSafeRelativePath(file.name))
                return std::nullopt;
            file.data.assign(data.begin(), data.end());
            files.push_back(std::move(file));
        }
        return files;
    }

    std::optional<Payload> ReadFolder(const std::filesystem::path& folder)
    {
        Payload files;
        std::error_code error;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(folder, error))
        {
            if (!entry.is_regular_file())
                continue;
            std::ifstream stream(entry.path(), std::ios::binary);
            PayloadFile file{std::filesystem::relative(entry.path(), folder),
                             {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()}};
            if (stream.bad() || file.data.size() != entry.file_size())
                return std::nullopt;
            files.push_back(std::move(file));
        }
        if (error || files.empty())
            return std::nullopt;
        // Alike files together compress better, and the same input always gives the same exe.
        std::sort(files.begin(), files.end(),
                  [](const PayloadFile& a, const PayloadFile& b)
                  {
                      return std::pair(a.name.extension().wstring(), a.name.wstring()) <
                             std::pair(b.name.extension().wstring(), b.name.wstring());
                  });
        return files;
    }

    bool WriteSetup(const std::filesystem::path& stub, const std::filesystem::path& out,
                    const std::vector<std::uint8_t>& packed)
    {
        std::error_code error;
        std::filesystem::copy_file(stub, out, std::filesystem::copy_options::overwrite_existing, error);
        if (error || packed.empty())
            return false;
        HANDLE update = BeginUpdateResourceW(out.c_str(), FALSE);
        if (!update)
            return false;
        const bool ok = UpdateResourceW(update, RT_RCDATA, MAKEINTRESOURCEW(kPayloadResource),
                                        MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                                        const_cast<std::uint8_t*>(packed.data()), static_cast<DWORD>(packed.size()));
        return EndUpdateResourceW(update, !ok) && ok;
    }

    bool HasPayload()
    {
        return FindResourceW(nullptr, MAKEINTRESOURCEW(kPayloadResource), RT_RCDATA) != nullptr;
    }

    std::optional<Payload> OwnPayload()
    {
        HRSRC found      = FindResourceW(nullptr, MAKEINTRESOURCEW(kPayloadResource), RT_RCDATA);
        HGLOBAL loaded   = found ? LoadResource(nullptr, found) : nullptr;
        const auto* data = loaded ? static_cast<const std::uint8_t*>(LockResource(loaded)) : nullptr;
        if (!data)
            return std::nullopt;
        return UnpackPayload({data, SizeofResource(nullptr, found)});
    }
}
