#include "Updates.h"

#include <Windows.h>

#include <bcrypt.h>
#include <wincrypt.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>

#include "AltTabPlus.Common/Hash.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Settings/Json.h"
#include "Http.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

namespace AltTabPlus::Engine
{
    namespace
    {
        constexpr const wchar_t* kHost = L"api.github.com";
        constexpr const wchar_t* kPath = L"/repos/Reuben-Miller-03/AltTabPlus/releases/latest";

        constexpr std::uint64_t kMaxSetupBytes = 300ull * 1024 * 1024;

        std::vector<std::uint8_t> FromBase64(std::string_view text)
        {
            DWORD size = 0;
            if (text.empty() || !CryptStringToBinaryA(text.data(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64,
                                                      nullptr, &size, nullptr, nullptr))
                return {};
            std::vector<std::uint8_t> bytes(size);
            if (!CryptStringToBinaryA(text.data(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64, bytes.data(),
                                      &size, nullptr, nullptr))
                return {};
            bytes.resize(size);
            return bytes;
        }

        // "https://github.com/x/y" → "/x/y"; empty for any other address.
        std::string GitHubPath(const std::string& url)
        {
            constexpr std::string_view kPrefix = "https://github.com/Reuben-Miller-03/";
            return url.starts_with(kPrefix) ? url.substr(std::string_view("https://github.com").size()) : std::string();
        }

        bool Number(std::string_view text, int& out)
        {
            if (text.empty() || text.size() > 9)
                return false;
            const auto result = std::from_chars(text.data(), text.data() + text.size(), out);
            return result.ec == std::errc() && result.ptr == text.data() + text.size();
        }
    }

    std::optional<Version> ParseVersion(std::string_view text)
    {
        if (!text.empty() && (text.front() == 'v' || text.front() == 'V'))
            text.remove_prefix(1);
        Version version;
        if (const auto dash = text.find('-'); dash != std::string_view::npos)
        {
            version.prerelease = std::string(text.substr(dash + 1));
            text               = text.substr(0, dash);
            if (version.prerelease.empty())
                return std::nullopt;
        }
        const auto first  = text.find('.');
        const auto second = first == std::string_view::npos ? first : text.find('.', first + 1);
        if (second == std::string_view::npos)
            return std::nullopt;
        if (!Number(text.substr(0, first), version.major) ||
            !Number(text.substr(first + 1, second - first - 1), version.minor) ||
            !Number(text.substr(second + 1), version.patch))
            return std::nullopt;
        return version;
    }

    int CompareVersions(const Version& a, const Version& b)
    {
        if (a.major != b.major)
            return a.major < b.major ? -1 : 1;
        if (a.minor != b.minor)
            return a.minor < b.minor ? -1 : 1;
        if (a.patch != b.patch)
            return a.patch < b.patch ? -1 : 1;
        if (a.prerelease == b.prerelease)
            return 0;
        if (a.prerelease.empty())
            return 1; // the release is newer than its pre-releases
        if (b.prerelease.empty())
            return -1;
        return a.prerelease < b.prerelease ? -1 : 1; // good enough for beta.1 < beta.2 < rc.1
    }

    std::optional<ReleaseInfo> ParseRelease(std::string_view json, std::string_view architecture)
    {
        const std::string setupName = "-setup-" + std::string(architecture) + ".exe";
        const auto parsed           = Settings::ParseJson(json);
        if (!parsed || !parsed.value->is_object())
            return std::nullopt;
        const auto& release = *parsed.value;
        if (!release.contains("tag_name") || !release["tag_name"].is_string())
            return std::nullopt;
        ReleaseInfo info;
        info.tag        = release["tag_name"].get<std::string>();
        info.url        = release.value("html_url", std::string());
        info.prerelease = release.value("prerelease", false);
        if (!ParseVersion(info.tag) || info.url.rfind("https://github.com/", 0) != 0)
            return std::nullopt; // only ever offer a GitHub release page
        if (const auto assets = release.find("assets"); assets != release.end() && assets->is_array())
        {
            for (const auto& asset : *assets)
            {
                if (!asset.is_object() || !asset.contains("name") || !asset["name"].is_string() ||
                    !asset.contains("browser_download_url") || !asset["browser_download_url"].is_string())
                    continue;
                const auto name = asset["name"].get<std::string>();
                const auto path = GitHubPath(asset["browser_download_url"].get<std::string>());
                if (name.ends_with(setupName))
                {
                    info.setupPath = path;
                    if (const auto size = asset.find("size"); size != asset.end() && size->is_number_unsigned())
                        info.setupSize = size->get<std::uint64_t>();
                }
                else if (name.ends_with(setupName + ".sig"))
                {
                    info.signaturePath = path;
                }
            }
        }
        return info;
    }

    bool UpdateCheckDue(std::optional<std::chrono::system_clock::time_point> lastCheck,
                        std::chrono::system_clock::time_point now)
    {
        return !lastCheck || now < *lastCheck || now - *lastCheck >= kUpdateCheckInterval;
    }

    std::optional<ReleaseInfo> FindNewerRelease(std::string_view current)
    {
        const auto installed = ParseVersion(current);
        if (!installed)
            return std::nullopt;

        const auto response = HttpsGet(kHost, kPath, 1 << 20, L"Accept: application/vnd.github+json");
        const auto status   = response.status;
        const std::string body(response.body.begin(), response.body.end());
        if (!response.Ok())
        {
            ATP_LOG_INFO("Update check: no release found (HTTP {})", status);
            return std::nullopt;
        }
        const auto release = ParseRelease(body);
        if (!release || release->prerelease)
            return std::nullopt;
        const auto latest = ParseVersion(release->tag);
        if (!latest || CompareVersions(*latest, *installed) <= 0)
        {
            ATP_LOG_INFO("Update check: {} is the latest", current);
            return std::nullopt;
        }
        ATP_LOG_INFO("Update check: {} is available", release->tag);
        return release;
    }

    std::string_view UpdateKey()
    {
#ifdef ATP_UPDATE_KEY
        return ATP_UPDATE_KEY;
#else
        return {};
#endif
    }

    std::string UpdateStatement(std::string_view version, std::string_view setupSha256Hex)
    {
        return "AltTabPlus update\n" + std::string(version) + "\n" + std::string(setupSha256Hex) + "\n";
    }

    bool VerifyUpdate(std::span<const std::uint8_t> setup, std::string_view version, std::string_view signature,
                      std::string_view publicKey)
    {
        const auto point = FromBase64(publicKey);
        auto signed64    = FromBase64(signature);
        if (point.size() != 64 || signed64.size() != 64)
            return false;
        const std::string statement = UpdateStatement(version, Common::Sha256Hex(setup));
        std::array<UCHAR, 32> hash{};
        if (!BCRYPT_SUCCESS(BCryptHash(
                BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(statement.data())),
                static_cast<ULONG>(statement.size()), hash.data(), static_cast<ULONG>(hash.size()))))
            return false;
        BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
        std::vector<UCHAR> blob(sizeof(header) + point.size());
        std::memcpy(blob.data(), &header, sizeof(header));
        std::copy(point.begin(), point.end(), blob.begin() + sizeof(header));
        BCRYPT_KEY_HANDLE key = nullptr;
        if (!BCRYPT_SUCCESS(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key,
                                                blob.data(), static_cast<ULONG>(blob.size()), 0)))
            return false;
        const bool ok = BCRYPT_SUCCESS(BCryptVerifySignature(key, nullptr, hash.data(), static_cast<ULONG>(hash.size()),
                                                             signed64.data(), static_cast<ULONG>(signed64.size()), 0));
        BCryptDestroyKey(key);
        return ok;
    }

    std::optional<std::filesystem::path> DownloadUpdate(const ReleaseInfo& release, std::string_view publicKey,
                                                        const std::filesystem::path& folder)
    {
        if (publicKey.empty() || release.setupPath.empty() || release.signaturePath.empty() ||
            !ParseVersion(release.tag))
            return std::nullopt;
        const std::string version = release.tag.front() == 'v' ? release.tag.substr(1) : release.tag;
        const auto get            = [](const std::string& path, std::uint64_t most)
        { return HttpsGet(L"github.com", std::wstring(path.begin(), path.end()), most); };
        const auto signature = get(release.signaturePath, 1024);
        if (!signature.Ok())
            return std::nullopt;
        const auto setup = get(release.setupPath, kMaxSetupBytes);
        if (!setup.Ok() || (release.setupSize && setup.body.size() != release.setupSize))
        {
            ATP_LOG_WARN("Update {}: the download didn't finish (HTTP {})", version, setup.status);
            return std::nullopt;
        }
        if (!VerifyUpdate(setup.body, version, std::string(signature.body.begin(), signature.body.end()), publicKey))
        {
            ATP_LOG_ERROR("Update {}: the signature isn't ours; not installing it", version);
            return std::nullopt;
        }
        std::error_code error;
        std::filesystem::remove_all(folder, error); // earlier downloads
        std::filesystem::create_directories(folder, error);
        const auto file = folder / ("AltTabPlus-" + version + "-setup-" + std::string(kSetupArchitecture) + ".exe");
        std::ofstream stream(file, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(setup.body.data()), static_cast<std::streamsize>(setup.body.size()));
        stream.close();
        if (!stream)
            return std::nullopt;
        ATP_LOG_INFO("Update {}: downloaded and checked", version);
        return file;
    }

    std::chrono::milliseconds UpdateWait(std::chrono::milliseconds idle)
    {
        return std::max(std::chrono::milliseconds(0), std::chrono::milliseconds(kUpdateIdleTime) - idle);
    }
}
