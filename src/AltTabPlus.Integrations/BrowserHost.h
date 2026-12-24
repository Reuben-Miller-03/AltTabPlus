#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace AltTabPlus::Integrations
{
    // Registering AltTabPlus.TabHost.exe as a native messaging host, so the browsers let the
    // AltTab+ extension start it. Per user only (HKCU, no admin): one
    // host manifest for Chromium browsers and one for Firefox in the app's local data folder,
    // and a registry key per browser family pointing at it. Done when the extension provider is
    // turned on, undone when it's turned off or by --uninstall.

    // The unpacked extension's id: fixed by the public key in extensions/browser/manifest.json.
    inline constexpr char kChromiumExtensionId[] = "nakdodnlemoimjjlcbhkcgdcbmkmfjbp";
    // The ids the Chrome Web Store and Edge Add-ons gave the extension: add each
    // here once it's listed, or that copy may not start the host.
    inline constexpr std::array<const char*, 0> kStoreExtensionIds{};
    inline constexpr char kFirefoxExtensionId[] = "tabs@alttabplus.app";

    // The id Chromium gives an unpacked extension with this public key (DER SubjectPublicKeyInfo,
    // the manifest's "key" decoded): the first 16 bytes of its SHA-256, each hex digit as a–p.
    std::string ChromiumExtensionIdFromKey(const std::vector<std::uint8_t>& publicKey);

    std::string ChromiumHostManifest(const std::filesystem::path& hostExe);
    std::string FirefoxHostManifest(const std::filesystem::path& hostExe);

    struct RegistryEntry
    {
        std::wstring key;     // under HKEY_CURRENT_USER
        bool firefox = false; // points at the Firefox manifest
    };
    // Edge reads its own key, then Chromium's and Chrome's; Brave and Vivaldi read Chrome's.
    std::vector<RegistryEntry> BrowserHostRegistryKeys();

    // Writes the manifests into `folder` and the registry keys. Idempotent.
    bool RegisterBrowserHost(const std::filesystem::path& folder, const std::filesystem::path& hostExe,
                             std::string* error = nullptr);
    // Removes the keys that point into `folder` (never another app's) and the manifests.
    void UnregisterBrowserHost(const std::filesystem::path& folder);
    // Whether every key points at the manifests in `folder`.
    bool IsBrowserHostRegistered(const std::filesystem::path& folder);

    // AltTabPlus.TabHost.exe next to this exe, or empty if it isn't there.
    std::filesystem::path FindHostExe();
}
