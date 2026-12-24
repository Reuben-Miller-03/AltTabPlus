#include <gtest/gtest.h>

#include <fstream>
#include <string>
#include <vector>

#include "AltTabPlus.Common/Hash.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Gallery.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Engine/GalleryClient.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Customization;
using namespace AltTabPlus::Engine;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    void Write(const std::filesystem::path& file, std::string_view text)
    {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary).write(text.data(), static_cast<std::streamsize>(text.size()));
    }

    // A gallery folder with one exported package (a theme) and its index.
    struct LocalGallery
    {
        TempDirectory author, gallery;
        GalleryEntry entry;

        LocalGallery()
        {
            Write(author.Path() / L"themes" / L"dusk.json",
                  R"({"version": 1, "displayName": "Dusk", "basedOn": "dark"})");
            PackageManifest m;
            m.id            = "com.example.dusk";
            m.name          = "Dusk";
            m.version       = "1.0.0";
            m.themes        = {"dusk"};
            const auto file = gallery.Path() / L"packages" / L"dusk.alttabpack";
            std::filesystem::create_directories(file.parent_path());
            std::string error;
            EXPECT_TRUE(ExportPackage(Catalog(author.Path()), m, file, &error)) << error;

            entry.id      = m.id;
            entry.name    = m.name;
            entry.version = m.version;
            entry.file    = "packages/dusk.alttabpack";
            entry.preview = "previews/dusk.png";
            entry.size    = std::filesystem::file_size(file);
            entry.sha256  = *AltTabPlus::Common::Sha256HexOfFile(file);
            // Enough of a PNG for content sniffing.
            Write(gallery.Path() / L"previews" / L"dusk.png", std::string("\x89PNG\r\n\x1a\n0123456789abcdef", 24));
            WriteIndex();
        }

        void WriteIndex() const
        {
            GalleryIndex index;
            index.packages = {entry};
            Write(gallery.Path() / L"index.json", GalleryIndexToJson(index).dump());
        }

        std::string Source() const { return AltTabPlus::Common::ToUtf8((gallery.Path() / L"index.json").wstring()); }
    };
}

TEST(GalleryClient, ReadsALocalGalleryAndInstallsFromIt)
{
    LocalGallery g;
    const auto fetch = FetchGallery(g.Source());
    ASSERT_TRUE(fetch.ok) << fetch.error;
    ASSERT_EQ(fetch.index.packages.size(), 1u);
    EXPECT_TRUE(FetchGalleryPreview(fetch.location, fetch.index.packages[0]));

    TempDirectory downloads, user;
    const auto download = DownloadGalleryPackage(fetch.location, fetch.index.packages[0], downloads.Path());
    ASSERT_TRUE(download.ok) << download.error;

    const Catalog catalog(user.Path());
    const auto plan = InspectPackage(download.file, catalog, "1.4.0");
    ASSERT_TRUE(plan.CanInstall()) << plan.FirstError();
    EXPECT_EQ(CheckGalleryPackage(fetch.index.packages[0], plan), "");
    const auto result = InstallPackage(download.file, catalog, "1.4.0");
    ASSERT_TRUE(result.ok) << result.error;

    std::vector<PackageManifest> installed;
    for (const auto& package : InstalledPackages(catalog))
        installed.push_back(package.manifest);
    EXPECT_EQ(StatusOf(fetch.index.packages[0], installed, "1.4.0").state, GalleryState::Installed);
}

TEST(GalleryClient, RefusesADownloadThatDoesNotMatchTheIndex)
{
    LocalGallery g;
    g.entry.sha256 = std::string(64, '0');
    g.WriteIndex();
    const auto fetch = FetchGallery(g.Source());
    ASSERT_TRUE(fetch.ok) << fetch.error;
    TempDirectory downloads;
    const auto download = DownloadGalleryPackage(fetch.location, fetch.index.packages[0], downloads.Path());
    EXPECT_FALSE(download.ok);
    EXPECT_NE(download.error.find("SHA-256"), std::string::npos) << download.error;
    EXPECT_TRUE(std::filesystem::is_empty(downloads.Path())) << "nothing is kept";

    g.entry.size += 10;
    g.WriteIndex();
    const auto bigger = FetchGallery(g.Source());
    EXPECT_FALSE(DownloadGalleryPackage(bigger.location, bigger.index.packages[0], downloads.Path()).ok);
}

TEST(GalleryClient, PreviewsMustBePictures)
{
    LocalGallery g;
    Write(g.gallery.Path() / L"previews" / L"dusk.png", "<html>not a picture</html>");
    const auto fetch = FetchGallery(g.Source());
    ASSERT_TRUE(fetch.ok);
    EXPECT_FALSE(FetchGalleryPreview(fetch.location, fetch.index.packages[0]));
}

TEST(GalleryClient, ExplainsWhatCantBeRead)
{
    TempDirectory empty;
    const auto missing = FetchGallery(AltTabPlus::Common::ToUtf8((empty.Path() / L"index.json").wstring()));
    EXPECT_FALSE(missing.ok);
    EXPECT_FALSE(missing.error.empty());

    const auto http = FetchGallery("http://example.com/index.json");
    EXPECT_FALSE(http.ok);
    EXPECT_NE(http.error.find("https://"), std::string::npos);

    Write(empty.Path() / L"index.json", R"({"formatVersion": 9, "packages": []})");
    const auto newer = FetchGallery(AltTabPlus::Common::ToUtf8((empty.Path() / L"index.json").wstring()));
    EXPECT_FALSE(newer.ok);
    EXPECT_NE(newer.error.find("newer"), std::string::npos);
}
