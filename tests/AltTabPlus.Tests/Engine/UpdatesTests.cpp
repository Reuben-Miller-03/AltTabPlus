#include <gtest/gtest.h>

#include <Windows.h>

#include <bcrypt.h>
#include <wincrypt.h>

#include "AltTabPlus.Common/Hash.h"
#include "AltTabPlus.Engine/Updates.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

using namespace AltTabPlus::Engine;
using namespace std::chrono_literals;

TEST(Updates, ParsesSemVerWithOrWithoutV)
{
    const auto plain = ParseVersion("1.2.3");
    ASSERT_TRUE(plain);
    EXPECT_EQ(plain->minor, 2);
    const auto tagged = ParseVersion("v0.11.0-beta.1");
    ASSERT_TRUE(tagged);
    EXPECT_EQ(tagged->prerelease, "beta.1");
    for (const char* bad : {"", "1.2", "1.2.x", "v", "1..3", "1.2.3-", "99999999999.0.0"})
        EXPECT_FALSE(ParseVersion(bad)) << bad;
}

TEST(Updates, ComparesLikeSemVer)
{
    const auto v = [](const char* text) { return *ParseVersion(text); };
    EXPECT_LT(CompareVersions(v("0.11.0"), v("1.0.0")), 0);
    EXPECT_LT(CompareVersions(v("1.0.0-beta.1"), v("1.0.0")), 0) << "a pre-release is older than its release";
    EXPECT_LT(CompareVersions(v("1.0.0-beta.1"), v("1.0.0-beta.2")), 0);
    EXPECT_GT(CompareVersions(v("1.10.0"), v("1.9.9")), 0) << "numbers, not text";
    EXPECT_EQ(CompareVersions(v("v1.0.0"), v("1.0.0")), 0);
}

TEST(Updates, ReadsGitHubsLatestReleaseAnswer)
{
    const auto release = ParseRelease(R"({"tag_name": "v1.0.0", "prerelease": false,
        "html_url": "https://github.com/Reuben-Miller-03/AltTabPlus/releases/tag/v1.0.0", "body": "notes"})");
    ASSERT_TRUE(release);
    EXPECT_EQ(release->tag, "v1.0.0");
    EXPECT_FALSE(release->prerelease);
    EXPECT_FALSE(ParseRelease(R"({"message": "Not Found"})"));
    EXPECT_FALSE(ParseRelease("<html>rate limited</html>"));
    EXPECT_FALSE(ParseRelease(R"({"tag_name": "latest", "html_url": "https://github.com/x"})")) << "not a version";
    EXPECT_FALSE(ParseRelease(R"({"tag_name": "v2.0.0", "html_url": "https://evil.example/download"})"))
        << "only GitHub release pages are offered";
}

TEST(Updates, ChecksAtMostWeekly)
{
    const auto now = std::chrono::system_clock::now();
    EXPECT_TRUE(UpdateCheckDue(std::nullopt, now));
    EXPECT_FALSE(UpdateCheckDue(now - 24h, now));
    EXPECT_TRUE(UpdateCheckDue(now - 24h * 8, now));
    EXPECT_TRUE(UpdateCheckDue(now + 24h, now)) << "clock went backwards";
}

TEST(Updates, FindsTheSetupFileAndItsSignature)
{
    const auto release = ParseRelease(R"({"tag_name": "v1.0.0",
        "html_url": "https://github.com/Reuben-Miller-03/AltTabPlus/releases/tag/v1.0.0", "assets": [
        {"name": "AltTabPlus-1.0.0-portable-x64.zip", "size": 5,
         "browser_download_url": "https://github.com/Reuben-Miller-03/AltTabPlus/releases/download/v1.0.0/p.zip"},
        {"name": "AltTabPlus-1.0.0-setup-x64.exe", "size": 42,
         "browser_download_url": "https://github.com/Reuben-Miller-03/AltTabPlus/releases/download/v1.0.0/s.exe"},
        {"name": "AltTabPlus-1.0.0-setup-x64.exe.sig", "size": 88,
         "browser_download_url": "https://evil.example/s.exe.sig"}, 7, {"name": 3}]})");
    ASSERT_TRUE(release);
    EXPECT_EQ(release->setupPath, "/Reuben-Miller-03/AltTabPlus/releases/download/v1.0.0/s.exe");
    EXPECT_EQ(release->setupSize, 42u);
    EXPECT_EQ(release->signaturePath, "") << "only from this project's releases";
    EXPECT_FALSE(DownloadUpdate(*release, "key", "unused")) << "no signature, no download";
}

TEST(Updates, TakesTheSetupFileForItsOwnProcessor)
{
    const char* json = R"({"tag_name": "v1.0.0",
        "html_url": "https://github.com/Reuben-Miller-03/AltTabPlus/releases/tag/v1.0.0", "assets": [
        {"name": "AltTabPlus-1.0.0-setup-arm64.exe", "size": 7,
         "browser_download_url": "https://github.com/Reuben-Miller-03/AltTabPlus/releases/download/v1.0.0/arm.exe"},
        {"name": "AltTabPlus-1.0.0-setup-arm64.exe.sig", "size": 88,
         "browser_download_url": "https://github.com/Reuben-Miller-03/AltTabPlus/releases/download/v1.0.0/arm.sig"}]})";
    const auto arm   = ParseRelease(json, "arm64");
    ASSERT_TRUE(arm);
    EXPECT_EQ(arm->setupPath, "/Reuben-Miller-03/AltTabPlus/releases/download/v1.0.0/arm.exe");
    EXPECT_EQ(arm->signaturePath, "/Reuben-Miller-03/AltTabPlus/releases/download/v1.0.0/arm.sig");
    const auto x64 = ParseRelease(json, "x64");
    ASSERT_TRUE(x64);
    EXPECT_EQ(x64->setupPath, "") << "never another processor's setup file";
}

namespace
{
    std::string Base64(const UCHAR* data, DWORD size)
    {
        DWORD length = 0;
        CryptBinaryToStringA(data, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &length);
        std::string text(length, '\0');
        CryptBinaryToStringA(data, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, text.data(), &length);
        text.resize(length);
        return text;
    }

    // A key made for the test, standing in for the owner's.
    struct TestKey
    {
        BCRYPT_KEY_HANDLE key = nullptr;
        TestKey()
        {
            BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, &key, 256, 0);
            BCryptFinalizeKeyPair(key, 0);
        }
        ~TestKey() { BCryptDestroyKey(key); }
        std::string Public() const
        {
            UCHAR blob[sizeof(BCRYPT_ECCKEY_BLOB) + 64] = {};
            ULONG size                                  = 0;
            BCryptExportKey(key, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob, sizeof(blob), &size, 0);
            return Base64(blob + sizeof(BCRYPT_ECCKEY_BLOB), 64);
        }
        std::string Sign(std::span<const std::uint8_t> file, std::string_view version) const
        {
            std::string statement = UpdateStatement(version, AltTabPlus::Common::Sha256Hex(file));
            UCHAR hash[32]        = {};
            BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(statement.data()),
                       static_cast<ULONG>(statement.size()), hash, sizeof(hash));
            UCHAR signature[64] = {};
            ULONG size          = 0;
            BCryptSignHash(key, nullptr, hash, sizeof(hash), signature, sizeof(signature), &size, 0);
            return Base64(signature, size);
        }
    };
}

TEST(Updates, OnlyOurSignatureForThatFileAndVersionIsAccepted)
{
    const TestKey ours, theirs;
    const std::vector<std::uint8_t> file(1000, 42), other(1000, 43);
    const auto signature = ours.Sign(file, "1.2.0");
    EXPECT_TRUE(VerifyUpdate(file, "1.2.0", signature, ours.Public()));
    EXPECT_FALSE(VerifyUpdate(other, "1.2.0", signature, ours.Public())) << "changed file";
    EXPECT_FALSE(VerifyUpdate(file, "1.3.0", signature, ours.Public())) << "an old setup under a new version";
    EXPECT_FALSE(VerifyUpdate(file, "1.2.0", signature, theirs.Public()));
    EXPECT_FALSE(VerifyUpdate(file, "1.2.0", "", ours.Public()));
    EXPECT_FALSE(VerifyUpdate(file, "1.2.0", "not base64!", ours.Public()));
    EXPECT_FALSE(VerifyUpdate(file, "1.2.0", signature, "")) << "a build without a key accepts nothing";
}

TEST(Updates, WaitsUntilThePcIsIdle)
{
    EXPECT_EQ(UpdateWait(0ms), 5min);
    EXPECT_EQ(UpdateWait(2min), 3min);
    EXPECT_EQ(UpdateWait(1h), 0ms);
}

// Talks to api.github.com, so it only runs with the integration tests.
TEST(UpdatesIntegration, RealRequestAnswersWithoutHanging)
{
    const auto start = std::chrono::steady_clock::now();
    const auto older = FindNewerRelease("0.0.1");   // newer than this if any release exists
    const auto newer = FindNewerRelease("999.0.0"); // nothing is newer than this
    EXPECT_FALSE(newer);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 25s) << "timeouts are 5 s per step";
    if (older)
        EXPECT_EQ(older->url.rfind("https://github.com/", 0), 0u);
}
