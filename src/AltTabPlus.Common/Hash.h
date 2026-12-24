#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace AltTabPlus::Common
{
    // SHA-256 through Windows' CNG (BCrypt), as 64 lower-case hex digits. Used to check that a
    // downloaded gallery package is the one the gallery's index lists.
    // Any thread; no state.
    std::string Sha256Hex(std::span<const std::uint8_t> data);
    // The file's hash, read in chunks; nullopt when it can't be read.
    std::optional<std::string> Sha256HexOfFile(const std::filesystem::path& file);
}
