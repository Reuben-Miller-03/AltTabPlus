#include "Package.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <span>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Zip.h"
#include "AltTabPlus.Common/ZipReader.h"
#include "JsonReader.h"
#include "Library.h"

namespace AltTabPlus::Customization
{
    namespace
    {
        using Severity = ValidationIssue::Severity;

        // The folders of a package and the catalog kind each holds (components have no kind).
        struct Section
        {
            std::string_view folder;
            std::string_view kind;
            std::vector<std::string> PackageManifest::* names;
        };
        constexpr Section kSections[] = {
            {"themes", "theme", &PackageManifest::themes},
            {"layouts", "layout", &PackageManifest::layouts},
            {"keymaps", "keymap", &PackageManifest::keymaps},
            {"components", "component", &PackageManifest::components},
        };
        // In the specification but not installed yet; a package listing them still installs.
        constexpr std::string_view kNotYet[] = {"presets", "profiles", "rules"};

        std::optional<CatalogKind> KindOf(std::string_view kind)
        {
            if (kind == "theme")
                return CatalogKind::Theme;
            if (kind == "layout")
                return CatalogKind::Layout;
            if (kind == "keymap")
                return CatalogKind::Keymap;
            return std::nullopt;
        }

        std::string Lower(std::string_view text)
        {
            std::string out(text);
            for (auto& c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        struct SemVer
        {
            int major = 0, minor = 0, patch = 0;
            std::string pre;
        };

        std::optional<SemVer> ParseSemVer(std::string_view text)
        {
            if (const auto plus = text.find('+'); plus != std::string_view::npos)
                text = text.substr(0, plus); // build metadata doesn't count
            SemVer v;
            if (const auto dash = text.find('-'); dash != std::string_view::npos)
            {
                v.pre = std::string(text.substr(dash + 1));
                text  = text.substr(0, dash);
                if (v.pre.empty())
                    return std::nullopt;
            }
            int* parts[] = {&v.major, &v.minor, &v.patch};
            for (int i = 0; i < 3; ++i)
            {
                const auto dot           = text.find('.');
                const std::string_view n = text.substr(0, dot);
                if (n.empty() || n.size() > 9 || (i < 2) == (dot == std::string_view::npos))
                    return std::nullopt;
                const auto [end, error] = std::from_chars(n.data(), n.data() + n.size(), *parts[i]);
                if (error != std::errc() || end != n.data() + n.size())
                    return std::nullopt;
                text = dot == std::string_view::npos ? std::string_view() : text.substr(dot + 1);
            }
            return v;
        }

        void Issue(std::vector<ValidationIssue>& issues, Severity severity, std::string path, std::string message)
        {
            issues.push_back({severity, std::move(path), std::move(message)});
        }

        void ParseWith(const Json& json, JsonReader& read, PackageManifest& m)
        {
            read.CheckKnownKeys(json, "",
                                {"$schema", "formatVersion", "id", "name", "version", "author", "description",
                                 "minAppVersion", "contents", "pairs"});
            read.Int(json, "formatVersion", "", m.formatVersion, 1, 1000);
            read.String(json, "id", "", m.id);
            read.String(json, "name", "", m.name);
            read.String(json, "version", "", m.version);
            read.String(json, "author", "", m.author);
            read.String(json, "description", "", m.description);
            read.String(json, "minAppVersion", "", m.minAppVersion);
            if (read.RecordingSchema())
            {
                read.Describe("/formatVersion", {{"description", "Package format version (1)"}});
                read.Describe("/id", {{"description", "Unique id, reverse-domain style: \"com.example.dusk\""},
                                      {"pattern", "^[a-z0-9-]+(\\.[a-z0-9-]+)+$"}});
                read.Describe("/name", {{"description", "Name shown to people"}});
                read.Describe("/version", {{"description", "Package version (SemVer, e.g. \"1.2.0\")"}});
                read.Describe("/minAppVersion", {{"description", "The oldest AltTab+ version that can install it"}});
            }

            const Json strings = {{"type", "array"}, {"items", {{"type", "string"}}}};
            if (const Json* contents = read.Object(json, "contents", ""))
            {
                read.CheckKnownKeys(*contents, "/contents",
                                    {"themes", "layouts", "keymaps", "components", "presets", "profiles", "rules"});
                for (const auto& section : kSections)
                {
                    const std::string path = "/contents/" + std::string(section.folder);
                    if (read.RecordingSchema())
                    {
                        Json schema = strings;
                        schema["description"] =
                            std::format("The {}s in {}/ (names without .json)", section.kind, section.folder);
                        read.Describe(path, schema);
                    }
                    const auto found = contents->find(section.folder);
                    if (found == contents->end())
                        continue;
                    if (!found->is_array())
                    {
                        read.Error(path, "expected a list of names");
                        continue;
                    }
                    for (std::size_t i = 0; i < found->size(); ++i)
                    {
                        const auto& item = (*found)[i];
                        if (item.is_string())
                            (m.*section.names).push_back(item.get<std::string>());
                        else
                            read.Error(path + "/" + std::to_string(i), "expected a name");
                    }
                }
                for (const auto key : kNotYet)
                {
                    if (read.RecordingSchema())
                        read.Describe("/contents/" + std::string(key),
                                      {{"description", "Not installed yet (planned)"}});
                    else if (contents->contains(key))
                        read.Warning("/contents/" + std::string(key),
                                     "packages can't install " + std::string(key) + " yet, so they're skipped");
                }
            }

            if (read.RecordingSchema())
                read.Describe("/pairs", {{"type", "array"},
                                         {"description", "A theme and a layout shown together as one look"},
                                         {"items",
                                          {{"type", "object"},
                                           {"properties",
                                            {{"name", {{"type", "string"}}},
                                             {"theme", {{"type", "string"}}},
                                             {"layout", {{"type", "string"}}}}},
                                           {"required", {"theme", "layout"}}}}});
            if (const auto pairs = json.find("pairs"); pairs != json.end())
            {
                if (!pairs->is_array())
                {
                    read.Error("/pairs", "expected a list");
                    return;
                }
                for (std::size_t i = 0; i < pairs->size(); ++i)
                {
                    const std::string path = "/pairs/" + std::to_string(i);
                    const auto& pair       = (*pairs)[i];
                    if (!pair.is_object())
                    {
                        read.Error(path, "expected an object with \"theme\" and \"layout\"");
                        continue;
                    }
                    PackagePair p;
                    read.String(pair, "name", path, p.name);
                    read.String(pair, "theme", path, p.theme);
                    read.String(pair, "layout", path, p.layout);
                    if (p.theme.empty() || p.layout.empty())
                        read.Error(path, "a pair needs a \"theme\" and a \"layout\"");
                    else
                        m.pairs.push_back(std::move(p));
                }
            }
        }

        // Component names a template uses ({"use": "<name>"}), anywhere in a document.
        void ComponentUses(const Json& json, std::set<std::string>& out, int depth = 0)
        {
            if (depth > 32)
                return;
            if (json.is_object())
            {
                if (const auto use = json.find("use"); use != json.end() && use->is_string())
                    out.insert(use->get<std::string>());
                for (const auto& [key, value] : json.items())
                    ComponentUses(value, out, depth + 1);
            }
            else if (json.is_array())
            {
                for (const auto& value : json)
                    ComponentUses(value, out, depth + 1);
            }
        }

        std::optional<Json> ParseBytes(const std::vector<std::uint8_t>& bytes, std::string& error)
        {
            auto parsed = Settings::ParseJson(std::string(bytes.begin(), bytes.end()));
            if (!parsed)
            {
                error = parsed.error;
                return std::nullopt;
            }
            if (!parsed.value->is_object())
            {
                error = "expected a JSON object";
                return std::nullopt;
            }
            return std::move(*parsed.value);
        }

        Common::ZipLimits PackageLimits()
        {
            Common::ZipLimits limits;
            limits.maxEntries    = kMaxPackageFiles;
            limits.maxEntryBytes = kMaxMediaFileBytes;
            limits.maxTotalBytes = kMaxPackageBytes;
            return limits;
        }

        // What InspectPackage found, kept for InstallPackage so it writes exactly what was checked.
        struct Checked
        {
            std::optional<Common::ZipArchive> archive;
            std::vector<std::string> files; // archive names to install (manifest-listed items and assets)
        };

        void Inspect(PackagePlan& plan, Checked& checked, const Catalog& catalog, std::string_view appVersion)
        {
            auto& issues    = plan.issues;
            const auto fail = [&](std::string message) { Issue(issues, Severity::Error, "", std::move(message)); };

            std::string error;
            checked.archive = Common::ZipArchive::Open(plan.source, PackageLimits(), &error);
            if (!checked.archive)
                return fail(error);
            const auto& archive      = *checked.archive;
            const auto* manifestItem = archive.Find("package.json");
            if (!manifestItem)
                return fail("This isn't an AltTab+ package (there's no package.json in it)");
            if (manifestItem->size > kMaxPackageJsonBytes)
                return fail("package.json is too big");
            const auto manifestBytes = archive.Read(*manifestItem, &error);
            if (!manifestBytes)
                return fail(error);
            const auto manifestJson = ParseBytes(*manifestBytes, error);
            if (!manifestJson)
                return fail("package.json: " + error);
            std::vector<ValidationIssue> manifestIssues;
            plan.manifest = ParsePackageManifest(*manifestJson, &manifestIssues);
            for (auto& issue : manifestIssues)
            {
                issue.message = "package.json" + issue.path + ": " + issue.message;
                issue.path    = "package.json" + issue.path;
                issues.push_back(std::move(issue));
            }
            const auto& m = plan.manifest;
            if (m.formatVersion > kPackageFormatVersion)
                return fail("This package needs a newer version of AltTab+");
            if (!IsValidPackageId(m.id))
                return fail(
                    std::format("\"{}\" isn't a valid package id (use something like \"com.example.dusk\")", m.id));
            if (m.name.empty())
                fail("The package has no name");
            if (!ParseSemVer(m.version))
                fail(std::format("\"{}\" isn't a version number like \"1.0.0\"", m.version));
            if (!m.minAppVersion.empty())
            {
                const auto needed = CompareVersions(appVersion, m.minAppVersion);
                if (!needed)
                    fail(std::format("\"{}\" isn't a version number like \"1.0.0\"", m.minAppVersion));
                else if (*needed < 0)
                    fail(std::format("This package needs AltTab+ {} or newer (this is {})", m.minAppVersion,
                                     appVersion));
            }
            for (const auto& installed : InstalledPackages(catalog))
            {
                if (installed.manifest.id == m.id)
                    plan.installedVersion = installed.manifest.version;
            }
            if (!plan.installedVersion.empty())
            {
                if (const auto order = CompareVersions(m.version, plan.installedVersion); order && *order < 0)
                    fail(std::format("A newer version ({}) of this package is already installed",
                                     plan.installedVersion));
            }

            // Assets: allowed by content, each within the background limits.
            std::set<std::string> assets; // lower case, without "assets/"
            for (const auto& item : archive.Items())
            {
                if (item.directory || !item.name.starts_with("assets/"))
                    continue;
                const auto bytes = archive.Read(item, &error);
                if (!bytes)
                {
                    fail(error);
                    continue;
                }
                const auto type =
                    SniffMedia(std::span<const std::uint8_t>(*bytes).first(std::min<std::size_t>(bytes->size(), 64)));
                if (type == MediaType::Unknown)
                {
                    fail(std::format("{} isn't a picture or a video; packages can't contain other files", item.name));
                    continue;
                }
                assets.insert(Lower(item.name.substr(7)));
                checked.files.push_back(item.name);
                ++plan.assetCount;
                plan.assetBytes += item.size;
            }

            // Every listed item: present, a valid name, loads cleanly, refers only to its assets.
            std::map<std::string, Json> components;
            std::vector<std::pair<const Section*, std::string>> listed;
            for (const auto& section : kSections)
            {
                for (const auto& name : m.*section.names)
                    listed.emplace_back(&section, name);
            }
            std::map<std::string, Json> documents; // archive name → parsed
            std::set<std::string> seen;
            for (const auto& [section, name] : listed)
            {
                const std::string file = std::format("{}/{}.json", section->folder, name);
                if (!Catalog::IsValidName(name))
                {
                    fail(std::format("\"{}\" isn't a valid {} name", name, section->kind));
                    continue;
                }
                if (!seen.insert(file).second)
                    continue;
                const auto* item = archive.Find(file);
                if (!item)
                {
                    fail(std::format("The package lists the {} \"{}\", but {} isn't in it", section->kind, name, file));
                    continue;
                }
                if (item->size > kMaxPackageJsonBytes)
                {
                    fail(file + " is too big");
                    continue;
                }
                const auto bytes = archive.Read(*item, &error);
                if (!bytes)
                {
                    fail(error);
                    continue;
                }
                auto json = ParseBytes(*bytes, error);
                if (!json)
                {
                    fail(file + ": " + error);
                    continue;
                }
                for (const auto& pointer : FileReferences(*json))
                {
                    const std::string reference = json->at(Json::json_pointer(pointer)).get<std::string>();
                    if (reference.empty())
                        continue;
                    if (!reference.starts_with("asset:"))
                    {
                        fail(std::format("{}{}: \"{}\" is outside the package; packages can only use their own "
                                         "assets (\"asset:<file>\")",
                                         file, pointer, reference));
                        continue;
                    }
                    std::string checkError;
                    const auto resolved  = ResolveAssetPath(reference, AssetBase{{}, L"P:\\package"}, &checkError);
                    std::string relative = reference.substr(6);
                    std::replace(relative.begin(), relative.end(), '\\', '/');
                    if (!resolved || !assets.contains(Lower(relative)))
                        fail(std::format("{}{}: \"{}\" isn't in the package", file, pointer, reference));
                }
                checked.files.push_back(file);
                PackageItem entry{std::string(section->kind), name, {}};
                if (const auto kind = KindOf(section->kind))
                {
                    if (Catalog::IsBuiltIn(*kind, name))
                        fail(std::format("\"{}\" is the name of a built-in {}; rename it in the package", name,
                                         section->kind));
                    else if (catalog.IsUserFile(*kind, name))
                        entry.note =
                            std::format("you have your own {} called \"{}\"; yours is used", section->kind, name);
                }
                else if (std::error_code ec; std::filesystem::is_regular_file(
                             catalog.UserFolder() / L"components" / (Common::ToUtf16(name) + L".json"), ec))
                {
                    entry.note = std::format("you have your own component called \"{}\"; yours is used", name);
                }
                plan.items.push_back(std::move(entry));
                if (section->kind == "component")
                    components.emplace(name, *json);
                documents.emplace(file, std::move(*json));
            }

            // Check each file with its loader (layouts against the package's own components).
            for (const auto& [file, json] : documents)
            {
                std::vector<ValidationIssue> fileIssues;
                std::string basedOn = json.value("basedOn", std::string());
                std::optional<CatalogKind> kind;
                if (file.starts_with("themes/"))
                {
                    kind = CatalogKind::Theme;
                    ParseTheme(json, &fileIssues);
                }
                else if (file.starts_with("layouts/"))
                {
                    kind = CatalogKind::Layout;
                    ParseLayout(json, &fileIssues, &components);
                }
                else if (file.starts_with("keymaps/"))
                {
                    kind = CatalogKind::Keymap;
                    ParseKeymapDocument(json, &fileIssues);
                }
                if (kind && !basedOn.empty())
                {
                    const std::string base = std::format("{}/{}.json", Catalog::FolderName(*kind), basedOn);
                    if (!Catalog::IsBuiltIn(*kind, basedOn) && !documents.contains(base))
                        fail(std::format("{} is based on \"{}\", which isn't built in or in the package", file,
                                         basedOn));
                }
                for (auto& issue : fileIssues)
                {
                    issue.message = file + issue.path + ": " + issue.message;
                    issue.path    = file + issue.path;
                    issues.push_back(std::move(issue));
                }
            }

            // Pairs name a theme and layout that will exist once it's installed.
            for (const auto& pair : m.pairs)
            {
                const bool theme  = Catalog::IsBuiltIn(CatalogKind::Theme, pair.theme) ||
                                    documents.contains("themes/" + pair.theme + ".json");
                const bool layout = Catalog::IsBuiltIn(CatalogKind::Layout, pair.layout) ||
                                    documents.contains("layouts/" + pair.layout + ".json");
                if (!theme || !layout)
                    Issue(issues, Severity::Warning, "package.json/pairs",
                          std::format("The look \"{}\" uses a theme or layout that isn't in the package, so it's "
                                      "left out",
                                      pair.name.empty() ? pair.theme + " + " + pair.layout : pair.name));
            }

            // Anything else in the archive is ignored, and said so.
            for (const auto& item : archive.Items())
            {
                if (item.directory || item.name == "package.json" || item.name.starts_with("assets/") ||
                    documents.contains(item.name))
                    continue;
                Issue(issues, Severity::Warning, item.name,
                      std::format("{} isn't listed in package.json, so it isn't installed", item.name));
            }
        }

        bool WriteBytes(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes, std::string& error)
        {
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            out.close();
            if (!out)
            {
                error = "Couldn't write " + Common::ToUtf8(file.filename().wstring());
                return false;
            }
            return true;
        }

        std::vector<std::uint8_t> ToBytes(const std::string& text)
        {
            return {text.begin(), text.end()};
        }
    }

    bool IsValidPackageId(std::string_view id) noexcept
    {
        if (id.empty() || id.size() > 100 || id.front() == '.' || id.back() == '.' || id.find('.') == id.npos ||
            id.find("..") != id.npos)
            return false;
        return std::all_of(id.begin(), id.end(), [](char c)
                           { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.'; });
    }

    std::optional<int> CompareVersions(std::string_view a, std::string_view b)
    {
        if (a.starts_with('v'))
            a.remove_prefix(1);
        if (b.starts_with('v'))
            b.remove_prefix(1);
        const auto x = ParseSemVer(a);
        const auto y = ParseSemVer(b);
        if (!x || !y)
            return std::nullopt;
        const std::pair<int, int> parts[] = {{x->major, y->major}, {x->minor, y->minor}, {x->patch, y->patch}};
        for (const auto& [p, q] : parts)
        {
            if (p != q)
                return p < q ? -1 : 1;
        }
        if (x->pre == y->pre)
            return 0;
        if (x->pre.empty() || y->pre.empty())
            return x->pre.empty() ? 1 : -1; // 1.0.0-beta < 1.0.0
        return x->pre < y->pre ? -1 : 1;
    }

    PackageManifest ParsePackageManifest(const Json& json, std::vector<ValidationIssue>* issues)
    {
        PackageManifest manifest;
        manifest.formatVersion = 0;
        JsonReader read(issues);
        if (!json.is_object())
        {
            read.Error("", "expected a JSON object");
            return manifest;
        }
        ParseWith(json, read, manifest);
        if (manifest.formatVersion == 0)
            read.Error("/formatVersion", "missing (use 1)");
        return manifest;
    }

    Json PackageManifestToJson(const PackageManifest& m)
    {
        Json json;
        json["formatVersion"] = m.formatVersion;
        json["id"]            = m.id;
        json["name"]          = m.name;
        json["version"]       = m.version;
        if (!m.author.empty())
            json["author"] = m.author;
        if (!m.description.empty())
            json["description"] = m.description;
        if (!m.minAppVersion.empty())
            json["minAppVersion"] = m.minAppVersion;
        Json contents = Json::object();
        for (const auto& section : kSections)
        {
            if (!(m.*section.names).empty())
                contents[std::string(section.folder)] = m.*section.names;
        }
        json["contents"] = std::move(contents);
        if (!m.pairs.empty())
        {
            Json pairs = Json::array();
            for (const auto& pair : m.pairs)
            {
                Json p;
                if (!pair.name.empty())
                    p["name"] = pair.name;
                p["theme"]  = pair.theme;
                p["layout"] = pair.layout;
                pairs.push_back(std::move(p));
            }
            json["pairs"] = std::move(pairs);
        }
        return json;
    }

    Json PackageJsonSchema()
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        PackageManifest ignored;
        ParseWith(Json::object(), read, ignored);
        schema["required"] = {"formatVersion", "id", "name", "version"};
        return schema;
    }

    bool PackagePlan::CanInstall() const noexcept
    {
        return std::none_of(issues.begin(), issues.end(),
                            [](const ValidationIssue& issue) { return issue.severity == Severity::Error; });
    }

    std::string PackagePlan::FirstError() const
    {
        for (const auto& issue : issues)
        {
            if (issue.severity == Severity::Error)
                return issue.message;
        }
        return {};
    }

    PackagePlan InspectPackage(const std::filesystem::path& file, const Catalog& catalog, std::string_view appVersion)
    {
        PackagePlan plan;
        plan.source = file;
        Checked checked;
        Inspect(plan, checked, catalog, appVersion);
        return plan;
    }

    PackageResult InstallPackage(const std::filesystem::path& file, const Catalog& catalog, std::string_view appVersion)
    {
        PackageResult result;
        result.plan.source = file;
        Checked checked;
        Inspect(result.plan, checked, catalog, appVersion);
        if (!result.plan.CanInstall())
        {
            result.error = result.plan.FirstError();
            return result;
        }
        if (catalog.UserFolder().empty())
        {
            result.error = "There's no settings folder to install into";
            return result;
        }

        const auto& id         = result.plan.manifest.id;
        const auto packages    = catalog.PackagesFolder();
        const auto destination = packages / Common::ToUtf16(id);
        const auto staging     = packages / (L".install-" + Common::ToUtf16(id));
        const auto previous    = packages / (L".old-" + Common::ToUtf16(id));
        std::error_code ec;
        std::filesystem::remove_all(staging, ec);
        std::filesystem::remove_all(previous, ec);
        std::filesystem::create_directories(staging, ec);
        if (ec)
        {
            result.error = "Couldn't create the package folder";
            return result;
        }
        const auto abandon = [&](std::string message)
        {
            std::error_code ignored;
            std::filesystem::remove_all(staging, ignored);
            result.error = std::move(message);
            return result;
        };

        std::string error;
        Json manifest = PackageManifestToJson(result.plan.manifest);
        if (!WriteBytes(staging / L"package.json", ToBytes(Settings::DumpJson(manifest)), error))
            return abandon(error);
        for (const auto& name : checked.files)
        {
            const auto* item = checked.archive->Find(name);
            const auto bytes = item ? checked.archive->Read(*item, &error) : std::nullopt;
            if (!bytes)
                return abandon(error.empty() ? "The package changed while it was being installed" : error);
            // The name passed IsSafeArchiveName, so it stays inside the staging folder.
            if (!WriteBytes(staging / std::filesystem::path(Common::ToUtf16(name)).make_preferred(), *bytes, error))
                return abandon(error);
        }

        // Swap it in: the old version moves aside first so a failure can put it back.
        const bool replacing = std::filesystem::exists(destination, ec);
        if (replacing)
        {
            std::filesystem::rename(destination, previous, ec);
            if (ec)
                return abandon("The installed version is in use; close the switcher and try again");
        }
        std::filesystem::rename(staging, destination, ec);
        if (ec)
        {
            if (replacing)
                std::filesystem::rename(previous, destination, ec);
            return abandon("Couldn't move the package into place");
        }
        std::filesystem::remove_all(previous, ec);
        ATP_LOG_INFO("Installed package {} {}", id, result.plan.manifest.version);
        result.ok = true;
        return result;
    }

    bool UninstallPackage(const Catalog& catalog, std::string_view id, std::string* error)
    {
        if (!IsValidPackageId(id) || catalog.UserFolder().empty())
        {
            if (error)
                *error = "There's no such package";
            return false;
        }
        const auto folder = catalog.PackagesFolder() / Common::ToUtf16(id);
        std::error_code ec;
        if (!std::filesystem::is_directory(folder, ec))
        {
            if (error)
                *error = "There's no such package";
            return false;
        }
        std::filesystem::remove_all(folder, ec);
        if (ec)
        {
            if (error)
                *error = "Some of its files are in use; close the switcher and try again";
            return false;
        }
        ATP_LOG_INFO("Uninstalled package {}", id);
        return true;
    }

    std::vector<InstalledPackage> InstalledPackages(const Catalog& catalog)
    {
        std::vector<InstalledPackage> installed;
        if (catalog.UserFolder().empty())
            return installed;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(catalog.PackagesFolder(), ec))
        {
            const auto name = Common::ToUtf8(entry.path().filename().wstring());
            if (!entry.is_directory(ec) || !IsValidPackageId(name))
                continue;
            const auto text = Settings::ReadTextFile(entry.path() / L"package.json");
            const auto json = text ? Settings::ParseJson(*text) : Settings::JsonParseResult{};
            if (!json)
                continue;
            InstalledPackage package{ParsePackageManifest(*json.value, nullptr), entry.path()};
            if (package.manifest.id == name)
                installed.push_back(std::move(package));
        }
        std::sort(installed.begin(), installed.end(),
                  [](const auto& a, const auto& b) { return a.manifest.name < b.manifest.name; });
        return installed;
    }

    bool ExportPackage(const Catalog& catalog, PackageManifest manifest, const std::filesystem::path& destination,
                       std::string* errorOut, std::vector<ValidationIssue>* warnings)
    {
        const auto fail = [&](std::string message)
        {
            if (errorOut)
                *errorOut = std::move(message);
            return false;
        };
        if (!IsValidPackageId(manifest.id))
            return fail(
                std::format("\"{}\" isn't a valid package id (use something like \"com.example.dusk\")", manifest.id));
        if (manifest.name.empty())
            return fail("The package needs a name");
        if (!ParseSemVer(manifest.version))
            return fail(std::format("\"{}\" isn't a version number like \"1.0.0\"", manifest.version));
        manifest.formatVersion = kPackageFormatVersion;
        std::vector<ValidationIssue> ignored;
        auto& issues = warnings ? *warnings : ignored;

        std::vector<Common::ZipEntry> entries;
        std::map<std::filesystem::path, std::string> assetNames; // source → name in assets/
        std::set<std::string> usedNames;
        std::uint64_t assetBytes = 0;
        // Copies each referenced file into assets/ and points the reference there.
        const auto collectAssets = [&](Json& document, const std::string& label) -> bool
        {
            for (const auto& pointer : FileReferences(document))
            {
                auto& value = document.at(Json::json_pointer(pointer));
                const std::filesystem::path source(Common::ToUtf16(value.get<std::string>()));
                if (source.empty())
                    continue;
                if (const auto known = assetNames.find(source); known != assetNames.end())
                {
                    value = "asset:" + known->second;
                    continue;
                }
                std::error_code ec;
                const auto size = std::filesystem::file_size(source, ec);
                if (ec)
                {
                    Issue(issues, Severity::Warning, label + pointer,
                          std::format("{}: {} is missing, so it's left out", label, Common::ToUtf8(source.wstring())));
                    value = std::string();
                    continue;
                }
                if (size > kMaxMediaFileBytes)
                {
                    fail(std::format("{} is bigger than 50 MB", Common::ToUtf8(source.filename().wstring())));
                    return false;
                }
                std::ifstream in(source, std::ios::binary);
                std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
                if (SniffMedia(std::span<const std::uint8_t>(bytes).first(std::min<std::size_t>(bytes.size(), 64))) ==
                    MediaType::Unknown)
                {
                    fail(std::format("{} isn't a picture or a video", Common::ToUtf8(source.filename().wstring())));
                    return false;
                }
                assetBytes += bytes.size();
                if (assetBytes > kMaxPackageBytes)
                {
                    fail("The pictures and videos add up to more than 200 MB");
                    return false;
                }
                const std::string stem = SanitizeName(Common::ToUtf8(source.stem().wstring()), "asset");
                const std::string ext  = Lower(Common::ToUtf8(source.extension().wstring()));
                std::string name       = stem + ext;
                for (int n = 2; usedNames.contains(name); ++n)
                    name = std::format("{}-{}{}", stem, n, ext);
                usedNames.insert(name);
                assetNames.emplace(source, name);
                entries.push_back({"assets/" + name, std::move(bytes)});
                value = "asset:" + name;
            }
            return true;
        };

        std::set<std::string> uses;
        const std::pair<CatalogKind, std::vector<std::string>*> kinds[] = {
            {CatalogKind::Theme, &manifest.themes},
            {CatalogKind::Layout, &manifest.layouts},
            {CatalogKind::Keymap, &manifest.keymaps},
        };
        for (const auto& [kind, names] : kinds)
        {
            for (const auto& name : *names)
            {
                std::string error;
                auto document = ExportDocument(catalog, kind, name, &error);
                if (!document)
                    return fail(error);
                const std::string label = std::format("{}/{}.json", Catalog::FolderName(kind), name);
                if (kind != CatalogKind::Keymap)
                {
                    AbsolutizeFileReferences(*document, catalog.AssetBaseOf(kind, name), issues, label);
                    if (!collectAssets(*document, label))
                        return false;
                    ComponentUses(*document, uses);
                }
                entries.push_back({label, ToBytes(Settings::DumpJson(*document)), true});
            }
        }

        // Components the layouts use, and the ones those use.
        const auto available = catalog.Components(&issues);
        manifest.components.clear();
        std::set<std::string> done;
        while (!uses.empty())
        {
            const std::string name = *uses.begin();
            uses.erase(uses.begin());
            if (!done.insert(name).second)
                continue;
            const auto found = available.find(name);
            if (found == available.end() || !Catalog::IsValidName(name))
            {
                Issue(issues, Severity::Warning, "", std::format("There's no component \"{}\" to include", name));
                continue;
            }
            Json document           = found->second;
            const std::string label = "components/" + name + ".json";
            if (!collectAssets(document, label))
                return false;
            ComponentUses(document, uses);
            manifest.components.push_back(name);
            entries.push_back({label, ToBytes(Settings::DumpJson(document)), true});
        }

        std::erase_if(
            manifest.pairs,
            [&](const PackagePair& pair)
            {
                const auto has = [](const std::vector<std::string>& list, const std::string& name)
                { return std::find(list.begin(), list.end(), name) != list.end(); };
                return !(has(manifest.themes, pair.theme) || Catalog::IsBuiltIn(CatalogKind::Theme, pair.theme)) ||
                       !(has(manifest.layouts, pair.layout) || Catalog::IsBuiltIn(CatalogKind::Layout, pair.layout));
            });
        Common::ZipEntry manifestEntry{"package.json", ToBytes(Settings::DumpJson(PackageManifestToJson(manifest))),
                                       true};
        entries.insert(entries.begin(), std::move(manifestEntry));
        std::string error;
        if (!Common::WriteZip(destination, entries, &error))
            return fail(error);
        return true;
    }
}
