#include <Windows.h>
#include <bcrypt.h>

#include "Hash.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace AltTabPlus::Common
{
    namespace
    {
        // One hash in progress; the pseudo-handle needs no provider to open or close.
        class Sha256
        {
        public:
            Sha256()
            {
                if (!BCRYPT_SUCCESS(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &m_hash, nullptr, 0, nullptr, 0, 0)))
                    m_hash = nullptr;
            }
            ~Sha256()
            {
                if (m_hash)
                    BCryptDestroyHash(m_hash);
            }
            Sha256(const Sha256&)            = delete;
            Sha256& operator=(const Sha256&) = delete;

            bool Add(const std::uint8_t* data, std::size_t size)
            {
                while (m_hash && size > 0)
                {
                    const auto chunk = static_cast<ULONG>(std::min<std::size_t>(size, 1u << 30));
                    if (!BCRYPT_SUCCESS(BCryptHashData(m_hash, const_cast<PUCHAR>(data), chunk, 0)))
                        return false;
                    data += chunk;
                    size -= chunk;
                }
                return m_hash != nullptr;
            }

            std::optional<std::string> Finish()
            {
                std::array<std::uint8_t, 32> digest{};
                if (!m_hash ||
                    !BCRYPT_SUCCESS(BCryptFinishHash(m_hash, digest.data(), static_cast<ULONG>(digest.size()), 0)))
                    return std::nullopt;
                static constexpr char kHex[] = "0123456789abcdef";
                std::string text;
                text.reserve(64);
                for (const auto byte : digest)
                {
                    text.push_back(kHex[byte >> 4]);
                    text.push_back(kHex[byte & 0xF]);
                }
                return text;
            }

        private:
            BCRYPT_HASH_HANDLE m_hash = nullptr;
        };
    }

    std::string Sha256Hex(std::span<const std::uint8_t> data)
    {
        Sha256 hash;
        if (!hash.Add(data.data(), data.size()))
            return {};
        return hash.Finish().value_or(std::string());
    }

    std::optional<std::string> Sha256HexOfFile(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        if (!in)
            return std::nullopt;
        Sha256 hash;
        std::vector<char> buffer(1 << 16);
        while (in)
        {
            in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto read = static_cast<std::size_t>(in.gcount());
            if (read > 0 && !hash.Add(reinterpret_cast<const std::uint8_t*>(buffer.data()), read))
                return std::nullopt;
        }
        if (in.bad())
            return std::nullopt;
        return hash.Finish();
    }
}
