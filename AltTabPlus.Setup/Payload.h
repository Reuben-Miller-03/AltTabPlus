#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace AltTabPlus::Setup
{
    // The app's files inside the setup exe: one block, compressed with Windows' own LZMS and
    // checked with SHA-256, stored as a resource so the exe's signature covers it.
    // Setup is one exe with no runtime to install first, so this uses no vcpkg library.
    struct PayloadFile
    {
        std::filesystem::path name; // relative, e.g. strings\en-US.json
        std::vector<std::uint8_t> data;
    };
    using Payload = std::vector<PayloadFile>;

    inline constexpr int kPayloadResource = 100;

    std::vector<std::uint8_t> PackPayload(const Payload& files);
    // nullopt when damaged, or when a name would leave the folder it's installed into.
    std::optional<Payload> UnpackPayload(std::span<const std::uint8_t> packed);

    std::optional<Payload> ReadFolder(const std::filesystem::path& folder);
    // Copies the setup exe `stub` to `out` with the payload inside (the build does this).
    bool WriteSetup(const std::filesystem::path& stub, const std::filesystem::path& out,
                    const std::vector<std::uint8_t>& packed);
    // Whether this exe has one at all: the uninstaller and a freshly built stub don't.
    bool HasPayload();
    // This exe's payload; nullopt without one, or when it's damaged.
    std::optional<Payload> OwnPayload();

    bool IsSafeRelativePath(const std::filesystem::path& path);
}
