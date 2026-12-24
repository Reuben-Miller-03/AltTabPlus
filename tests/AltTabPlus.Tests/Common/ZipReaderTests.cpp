#include <gtest/gtest.h>

#include <fstream>
#include <string>
#include <vector>

#include "AltTabPlus.Common/Zip.h"
#include "AltTabPlus.Common/ZipReader.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Common;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    std::vector<std::uint8_t> Bytes(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    std::vector<std::uint8_t> Load(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    void Save(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes)
    {
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    void Put32(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value)
    {
        for (int i = 0; i < 4; ++i)
            bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }

    // Offset of the first central directory entry of an archive WriteZip made (no comment).
    std::size_t CentralOffset(const std::vector<std::uint8_t>& bytes)
    {
        const std::size_t end = bytes.size() - 22;
        return bytes[end + 16] | (bytes[end + 17] << 8) | (bytes[end + 18] << 16) | (bytes[end + 19] << 24);
    }

    std::string OpenError(const std::filesystem::path& file, const ZipLimits& limits = {})
    {
        std::string error;
        return ZipArchive::Open(file, limits, &error) ? std::string() : error;
    }
}

TEST(ZipReader, ReadsStoredAndDeflatedEntries)
{
    TempDirectory folder;
    const auto file = folder.Path() / L"a.zip";
    std::string json(5000, ' ');
    json.replace(0, 13, "{\"name\": \"x\"}");
    std::vector<std::uint8_t> picture(300);
    std::uint32_t seed = 12345; // noise, like a compressed picture: deflate can't shrink it
    for (auto& byte : picture)
    {
        seed = seed * 1664525u + 1013904223u;
        byte = static_cast<std::uint8_t>(seed >> 24);
    }
    ASSERT_TRUE(
        WriteZip(file, {{"themes/x.json", Bytes(json), true}, {"assets/p.bin", picture, true}, {"assets/", {}}}));
    const auto archive = ZipArchive::Open(file);
    ASSERT_TRUE(archive);
    ASSERT_EQ(archive->Items().size(), 3u);
    const auto* themeItem = archive->Find("themes/x.json");
    ASSERT_TRUE(themeItem);
    EXPECT_EQ(themeItem->method, 8) << "text compresses";
    EXPECT_EQ(archive->Find("assets/p.bin")->method, 0) << "kept stored when deflate doesn't help";
    EXPECT_TRUE(archive->Find("assets/")->directory);
    EXPECT_EQ(archive->Read(*themeItem), Bytes(json));
    EXPECT_EQ(archive->Read(*archive->Find("assets/p.bin")), picture);
    EXPECT_EQ(archive->TotalSize(), json.size() + picture.size());
}

TEST(ZipReader, UnsafeNamesAreRecognised)
{
    for (const char* good : {"package.json", "themes/dusk.json", "assets/sub/a b.png", "assets/"})
        EXPECT_TRUE(IsSafeArchiveName(good)) << good;
    for (const char* bad :
         {"", "/etc/passwd", "../evil.json", "themes/../../x", "a/./b", "C:/x", "a\\b", "file.txt:stream",
          "assets/con.png", "NUL", "assets/COM1.json", "trail.", "trail /x", "a//b", "tab\tname", "q?.json"})
        EXPECT_FALSE(IsSafeArchiveName(bad)) << bad;
}

TEST(ZipReader, RefusesTraversalDuplicatesAndTooManyEntries)
{
    TempDirectory folder;
    const auto file = folder.Path() / L"a.zip";
    ASSERT_TRUE(WriteZip(file, {{"../evil.json", Bytes("{}")}}));
    EXPECT_NE(OpenError(file).find("unsafe file name"), std::string::npos);

    ASSERT_TRUE(WriteZip(file, {{"a.json", Bytes("1")}, {"A.JSON", Bytes("2")}}));
    EXPECT_NE(OpenError(file).find("twice"), std::string::npos);

    std::vector<ZipEntry> many;
    for (int i = 0; i < 6; ++i)
        many.push_back({"f" + std::to_string(i), Bytes("x")});
    ASSERT_TRUE(WriteZip(file, many));
    ZipLimits limits;
    limits.maxEntries = 5;
    EXPECT_NE(OpenError(file, limits).find("at most 5"), std::string::npos);
    EXPECT_EQ(OpenError(file), "");
}

TEST(ZipReader, RefusesZipBombsAndSizeLies)
{
    TempDirectory folder;
    const auto file = folder.Path() / L"bomb.zip";
    ASSERT_TRUE(WriteZip(file, {{"zeros.bin", std::vector<std::uint8_t>(20 * 1024 * 1024), true}}));
    EXPECT_NE(OpenError(file).find("zip bomb"), std::string::npos);

    // A header that claims less than the data inflates to: stopped at the claimed size.
    ZipLimits relaxed;
    relaxed.maxRatio = 1'000'000;
    auto bytes       = Load(file);
    const auto cd    = CentralOffset(bytes);
    Put32(bytes, cd + 24, 1000); // uncompressed size
    Save(file, bytes);
    const auto archive = ZipArchive::Open(file, relaxed);
    ASSERT_TRUE(archive);
    std::string error;
    EXPECT_FALSE(archive->Read(archive->Items()[0], &error));
    EXPECT_NE(error.find("bigger than it says"), std::string::npos);

    ZipLimits small;
    small.maxTotalBytes = 1024;
    ASSERT_TRUE(WriteZip(file, {{"a", std::vector<std::uint8_t>(800)}, {"b", std::vector<std::uint8_t>(800)}}));
    EXPECT_NE(OpenError(file, small).find("unpacks to more than"), std::string::npos);
}

TEST(ZipReader, RefusesLinksEncryptionAndDamage)
{
    TempDirectory folder;
    const auto file = folder.Path() / L"a.zip";
    ASSERT_TRUE(WriteZip(file, {{"link", Bytes("/etc/passwd")}}));
    const auto original = Load(file);
    const auto cd       = CentralOffset(original);

    auto link    = original;
    link[cd + 5] = 3;                     // made on Unix
    Put32(link, cd + 38, 0120777u << 16); // a symbolic link
    Save(file, link);
    EXPECT_NE(OpenError(file).find("link"), std::string::npos);

    auto encrypted    = original;
    encrypted[cd + 8] = 1;
    Save(file, encrypted);
    EXPECT_NE(OpenError(file).find("Encrypted"), std::string::npos);

    auto damaged = original;
    damaged[30 + std::string("link").size()] ^= 0xFF; // first data byte
    Save(file, damaged);
    const auto archive = ZipArchive::Open(file);
    ASSERT_TRUE(archive);
    std::string error;
    EXPECT_FALSE(archive->Read(archive->Items()[0], &error));
    EXPECT_NE(error.find("checksum"), std::string::npos);

    Save(file, Bytes("not a zip at all, just some text that is long enough"));
    EXPECT_NE(OpenError(file).find("isn't a zip"), std::string::npos);
    Save(file, std::vector<std::uint8_t>(original.begin(), original.begin() + original.size() / 2));
    EXPECT_NE(OpenError(file), "");
}
