#include "Gallery.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <set>

#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::Customization
{
    namespace
    {
        using Severity = ValidationIssue::Severity;

        std::string Lower(std::string_view text)
        {
            std::string out(text);
            std::transform(out.begin(), out.end(), out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        bool EndsWith(std::string_view text, std::string_view suffix)
        {
            return text.size() >= suffix.size() && Lower(text.substr(text.size() - suffix.size())) == suffix;
        }

        bool IsHostChar(char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
        }

        // RFC 3986 unreserved characters, '/' and percent escapes: nothing that starts a query,
        // fragment or another authority.
        bool IsPathChar(char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.' || c == '_' || c == '~' ||
                   c == '/' || c == '%';
        }

        std::string Text(const Json& object, const char* key, std::size_t limit)
        {
            const auto found = object.find(key);
            if (found == object.end() || !found->is_string())
                return {};
            auto text = found->get<std::string>();
            if (text.size() > limit)
                text = text.substr(0, limit); // byte cut; the UI shows U+FFFD for a split character
            return text;
        }

        bool IsVersion(const std::string& text)
        {
            return CompareVersions(text, text).has_value();
        }
    }

    std::optional<GalleryLocation> ParseGalleryLocation(std::string_view source)
    {
        constexpr std::string_view kHttps = "https://";
        if (source.size() > kHttps.size() && Lower(source.substr(0, kHttps.size())) == kHttps)
        {
            const auto rest  = source.substr(kHttps.size());
            const auto slash = rest.find('/');
            if (slash == std::string_view::npos || slash == 0)
                return std::nullopt;
            GalleryLocation location;
            location.host = Lower(rest.substr(0, slash));
            location.path = std::string(rest.substr(slash));
            if (!std::all_of(location.host.begin(), location.host.end(), IsHostChar) ||
                location.host.find('.') == std::string::npos || location.host.front() == '.' ||
                location.host.back() == '.')
                return std::nullopt;
            if (!std::all_of(location.path.begin(), location.path.end(), IsPathChar) ||
                location.path.find("/../") != std::string::npos || location.path.ends_with("/.."))
                return std::nullopt;
            return location;
        }
        if (source.find("://") != std::string_view::npos || source.empty())
            return std::nullopt; // http and every other scheme
        std::filesystem::path file(Common::ToUtf16(source));
        if (!file.is_absolute())
            return std::nullopt;
        GalleryLocation location;
        location.local = true;
        location.file  = file.lexically_normal();
        return location;
    }

    bool IsSafeGalleryPath(std::string_view relative) noexcept
    {
        if (relative.empty() || relative.size() > 200)
            return false;
        std::size_t start = 0;
        while (start <= relative.size())
        {
            auto end = relative.find('/', start);
            if (end == std::string_view::npos)
                end = relative.size();
            const auto segment = relative.substr(start, end - start);
            if (segment.empty() || segment.front() == '.')
                return false; // also rules out "." and ".."
            for (const char c : segment)
            {
                if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_'))
                    return false;
            }
            start = end + 1;
        }
        return true;
    }

    std::optional<GalleryLocation> ResolveGalleryItem(const GalleryLocation& index, std::string_view relative)
    {
        if (!IsSafeGalleryPath(relative))
            return std::nullopt;
        GalleryLocation item = index;
        if (index.local)
        {
            item.file = index.file.parent_path() / std::filesystem::path(Common::ToUtf16(relative));
            item.file.make_preferred();
            return item;
        }
        item.path = index.path.substr(0, index.path.rfind('/') + 1) + std::string(relative);
        return item;
    }

    std::string GalleryLocationText(const GalleryLocation& location)
    {
        return location.local ? Common::ToUtf8(location.file.wstring()) : "https://" + location.host + location.path;
    }

    GalleryIndex ParseGalleryIndex(std::string_view json, std::vector<ValidationIssue>* issues)
    {
        GalleryIndex index;
        const auto report = [&](Severity severity, std::string path, std::string message)
        {
            if (issues)
                issues->push_back({severity, std::move(path), std::move(message)});
        };
        const auto parsed = Settings::ParseJson(json);
        if (!parsed || !parsed.value->is_object())
        {
            report(Severity::Error, "", "This isn't a gallery index (index.json)");
            return index;
        }
        const Json& root = *parsed.value;
        const int format = root.contains("formatVersion") && root["formatVersion"].is_number_integer()
                               ? root["formatVersion"].get<int>()
                               : 0;
        if (format < 1)
        {
            report(Severity::Error, "/formatVersion", "The gallery index has no formatVersion");
            return index;
        }
        if (format > kGalleryFormatVersion)
        {
            report(Severity::Error, "/formatVersion", "This gallery needs a newer version of AltTab+");
            return index;
        }
        index.name = Text(root, "name", 100);
        if (!root.contains("packages") || !root["packages"].is_array())
        {
            report(Severity::Error, "/packages", "The gallery index has no list of packages");
            return index;
        }

        std::set<std::string> seen;
        const auto& list = root["packages"];
        for (std::size_t i = 0; i < list.size(); ++i)
        {
            const std::string path = std::format("/packages/{}", i);
            if (index.packages.size() >= kMaxGalleryEntries)
            {
                report(Severity::Warning, path,
                       std::format("Only the first {} packages are shown", kMaxGalleryEntries));
                break;
            }
            const auto& item = list[i];
            if (!item.is_object())
            {
                report(Severity::Error, path, "Not a package entry");
                continue;
            }
            GalleryEntry entry;
            entry.id            = Text(item, "id", 200);
            entry.name          = Text(item, "name", 100);
            entry.version       = Text(item, "version", 50);
            entry.author        = Text(item, "author", 100);
            entry.description   = Text(item, "description", 500);
            entry.minAppVersion = Text(item, "minAppVersion", 50);
            entry.file          = Text(item, "file", 300);
            entry.preview       = Text(item, "preview", 300);
            entry.sha256        = Lower(Text(item, "sha256", 100));
            if (item.contains("size") && item["size"].is_number_unsigned())
                entry.size = item["size"].get<std::uint64_t>();
            if (item.contains("tags") && item["tags"].is_array())
            {
                for (const auto& tag : item["tags"])
                {
                    if (tag.is_string() && entry.tags.size() < 10)
                        entry.tags.push_back(tag.get<std::string>().substr(0, 30));
                }
            }

            std::string problem;
            if (!IsValidPackageId(entry.id))
                problem = std::format("\"{}\" isn't a valid package id", entry.id);
            else if (entry.name.empty())
                problem = "It has no name";
            else if (!IsVersion(entry.version))
                problem = std::format("\"{}\" isn't a version number like \"1.0.0\"", entry.version);
            else if (!entry.minAppVersion.empty() && !IsVersion(entry.minAppVersion))
                problem = std::format("\"{}\" isn't a version number like \"1.0.0\"", entry.minAppVersion);
            else if (!IsSafeGalleryPath(entry.file) || !EndsWith(entry.file, ".alttabpack"))
                problem = std::format("\"{}\" isn't an .alttabpack file in the gallery's folder", entry.file);
            else if (!entry.preview.empty() && (!IsSafeGalleryPath(entry.preview) ||
                                                !(EndsWith(entry.preview, ".png") || EndsWith(entry.preview, ".jpg") ||
                                                  EndsWith(entry.preview, ".jpeg"))))
                problem = std::format("\"{}\" isn't a PNG or JPEG in the gallery's folder", entry.preview);
            else if (entry.size == 0 || entry.size > kMaxGalleryPackageBytes)
                problem = "Its size is missing or too big";
            else if (entry.sha256.size() != 64 ||
                     !std::all_of(entry.sha256.begin(), entry.sha256.end(),
                                  [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
                problem = "Its sha256 isn't 64 hex digits";
            else if (!seen.insert(entry.id).second)
                problem = std::format("{} is listed twice; the first entry is used", entry.id);
            if (!problem.empty())
            {
                report(Severity::Error, path, problem);
                continue;
            }
            index.packages.push_back(std::move(entry));
        }
        return index;
    }

    Json GalleryIndexToJson(const GalleryIndex& index)
    {
        Json root             = Json::object();
        root["formatVersion"] = kGalleryFormatVersion;
        if (!index.name.empty())
            root["name"] = index.name;
        Json list = Json::array();
        for (const auto& entry : index.packages)
        {
            Json item       = Json::object();
            item["id"]      = entry.id;
            item["name"]    = entry.name;
            item["version"] = entry.version;
            if (!entry.author.empty())
                item["author"] = entry.author;
            if (!entry.description.empty())
                item["description"] = entry.description;
            if (!entry.minAppVersion.empty())
                item["minAppVersion"] = entry.minAppVersion;
            if (!entry.tags.empty())
                item["tags"] = entry.tags;
            item["file"] = entry.file;
            if (!entry.preview.empty())
                item["preview"] = entry.preview;
            item["size"]   = entry.size;
            item["sha256"] = entry.sha256;
            list.push_back(std::move(item));
        }
        root["packages"] = std::move(list);
        return root;
    }

    GalleryStatus StatusOf(const GalleryEntry& entry, const std::vector<PackageManifest>& installed,
                           std::string_view appVersion)
    {
        GalleryStatus status;
        for (const auto& manifest : installed)
        {
            if (manifest.id == entry.id)
                status.installedVersion = manifest.version;
        }
        if (!status.installedVersion.empty())
        {
            const auto order = CompareVersions(entry.version, status.installedVersion);
            if (order && *order == 0)
            {
                status.state = GalleryState::Installed;
                return status;
            }
            if (order && *order < 0)
            {
                status.state = GalleryState::NewerInstalled;
                return status;
            }
        }
        if (!entry.minAppVersion.empty())
        {
            const auto order = CompareVersions(appVersion, entry.minAppVersion);
            if (order && *order < 0)
            {
                status.state = GalleryState::NeedsNewerApp;
                return status;
            }
        }
        status.state = status.installedVersion.empty() ? GalleryState::Available : GalleryState::UpdateAvailable;
        return status;
    }

    bool GalleryMatches(const GalleryEntry& entry, std::string_view query)
    {
        std::string haystack = Lower(entry.name + "\n" + entry.author + "\n" + entry.description + "\n" + entry.id);
        for (const auto& tag : entry.tags)
            haystack += "\n" + Lower(tag);
        const std::string needle = Lower(query);
        std::size_t start        = 0;
        while (start < needle.size())
        {
            auto end = needle.find_first_of(" \t", start);
            if (end == std::string::npos)
                end = needle.size();
            if (end > start && haystack.find(needle.substr(start, end - start)) == std::string::npos)
                return false;
            start = end + 1;
        }
        return true;
    }

    std::string CheckGalleryDownload(const GalleryEntry& entry, std::uint64_t size, std::string_view sha256)
    {
        if (size != entry.size)
            return std::format("The download is {} bytes, but the gallery lists {} bytes", size, entry.size);
        if (Lower(sha256) != entry.sha256)
            return "The download isn't the file the gallery lists (its SHA-256 doesn't match)";
        return {};
    }

    std::string CheckGalleryPackage(const GalleryEntry& entry, const PackagePlan& plan)
    {
        if (plan.manifest.id != entry.id)
            return std::format("The gallery lists {}, but the file holds {}", entry.id, plan.manifest.id);
        const auto order = CompareVersions(plan.manifest.version, entry.version);
        if (!order || *order != 0)
            return std::format("The gallery lists version {}, but the file holds {}", entry.version,
                               plan.manifest.version);
        return {};
    }
}
