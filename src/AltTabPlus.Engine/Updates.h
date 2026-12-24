#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace AltTabPlus::Engine
{
    // Updates: at most once a week, ask GitHub for the latest release
    // and, if it's newer, offer it in the tray menu. The installed app also downloads and
    // installs it (setting "Install updates automatically"), but only a setup file signed with
    // our release key; anything else is just offered. Nothing is sent apart from the requests,
    // and the setting "Check for updates" turns all of it off.

    struct Version
    {
        int major = 0, minor = 0, patch = 0;
        std::string prerelease; // "beta.1"; empty for a release
    };

    // "1.2.3", "v1.2.3-beta.1" → Version; nullopt if it isn't SemVer.
    std::optional<Version> ParseVersion(std::string_view text);
    // <0, 0, >0 like strcmp. A pre-release sorts before its release (1.0.0-beta < 1.0.0).
    int CompareVersions(const Version& a, const Version& b);

    struct ReleaseInfo
    {
        std::string tag; // "v1.0.0"
        std::string url; // the release page
        bool prerelease = false;
        // The setup file and its signature, as paths on github.com; empty when the release has none.
        std::string setupPath;
        std::string signaturePath;
        std::uint64_t setupSize = 0;
    };

    // GitHub's /releases/latest response → the release; nullopt for anything else.
    // `architecture` picks the setup file ("x64", "arm64"): an update keeps the kind that's installed.
#if defined(_M_ARM64)
    inline constexpr std::string_view kSetupArchitecture = "arm64";
#else
    inline constexpr std::string_view kSetupArchitecture = "x64";
#endif
    std::optional<ReleaseInfo> ParseRelease(std::string_view json, std::string_view architecture = kSetupArchitecture);

    inline constexpr std::chrono::hours kUpdateCheckInterval{24 * 7};
    bool UpdateCheckDue(std::optional<std::chrono::system_clock::time_point> lastCheck,
                        std::chrono::system_clock::time_point now);

    // A newer release than `current`, from GitHub (blocking, a few seconds at most: call it off
    // the UI thread). nullopt when up to date, offline, or the answer can't be read.
    std::optional<ReleaseInfo> FindNewerRelease(std::string_view current);

    // The release key's public half (packaging/update-key.pub, base64 of an ECDSA P-256 point:
    // X then Y), built into the app. Empty when a build has none: it then never installs
    // updates by itself. The private half stays with the owner.
    std::string_view UpdateKey();
    // Whether `signature` (base64, r then s) was made with the key for this file as this
    // version. The version is part of what's signed, so an old, genuine setup can't be passed
    // off as a new release.
    bool VerifyUpdate(std::span<const std::uint8_t> setup, std::string_view version, std::string_view signature,
                      std::string_view publicKey);
    // What's signed, before hashing.
    std::string UpdateStatement(std::string_view version, std::string_view setupSha256Hex);

    // Downloads the setup file, checks it and saves it in `folder`, which only administrators
    // may write to (it's run with their rights). Blocking, up to minutes. nullopt when it isn't
    // there, isn't complete or isn't ours.
    std::optional<std::filesystem::path> DownloadUpdate(const ReleaseInfo& release, std::string_view publicKey,
                                                        const std::filesystem::path& folder);

    // An update waits until nobody has used the PC for this long; how much longer to wait, 0 = now.
    inline constexpr std::chrono::minutes kUpdateIdleTime{5};
    std::chrono::milliseconds UpdateWait(std::chrono::milliseconds idle);
}
