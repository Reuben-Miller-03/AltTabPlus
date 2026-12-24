#include "Catalog.h"

#include <algorithm>
#include <format>
#include <system_error>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "BuiltIns.h"

namespace AltTabPlus::Customization
{
    namespace
    {
        constexpr int kMaxDepth = 8;
        using Severity          = ValidationIssue::Severity;

        const std::vector<BuiltInFile>& BuiltIns(CatalogKind kind)
        {
            switch (kind)
            {
            case CatalogKind::Theme:  return BuiltInThemes();
            case CatalogKind::Layout: return BuiltInLayouts();
            default:                  return BuiltInKeymaps();
            }
        }

        const BuiltInFile* FindBuiltIn(CatalogKind kind, std::string_view name)
        {
            for (const auto& file : BuiltIns(kind))
            {
                if (file.name == name)
                {
                    return &file;
                }
            }
            return nullptr;
        }

        // Names become file names, so keep them to a safe set (no paths, no "..").
        bool ValidName(std::string_view name)
        {
            if (name == "." || name.find("..") != std::string_view::npos)
            {
                return false;
            }
            if (name.empty() || name.size() > 64 || name.front() == '.')
            {
                return false;
            }
            return std::all_of(name.begin(), name.end(),
                               [](char c)
                               {
                                   return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                          c == '-' || c == '_' || c == '.';
                               });
        }

        std::string BasedOn(const Json& json)
        {
            const auto found = json.find("basedOn");
            return found != json.end() && found->is_string() ? found->get<std::string>() : std::string{};
        }

        void Add(std::vector<ValidationIssue>& issues, Severity severity, std::string message)
        {
            ATP_LOG_WARN("{}", message);
            issues.push_back({severity, "", std::move(message)});
        }

        void Append(std::vector<ValidationIssue>* out, std::vector<ValidationIssue>& issues)
        {
            if (out)
            {
                out->insert(out->end(), std::make_move_iterator(issues.begin()), std::make_move_iterator(issues.end()));
            }
        }
    }

    Catalog::Catalog(std::filesystem::path userFolder) : m_userFolder(std::move(userFolder)) {}

    std::string_view Catalog::FolderName(CatalogKind kind)
    {
        switch (kind)
        {
        case CatalogKind::Theme:  return "themes";
        case CatalogKind::Layout: return "layouts";
        default:                  return "keymaps";
        }
    }

    std::string_view Catalog::KindName(CatalogKind kind)
    {
        switch (kind)
        {
        case CatalogKind::Theme:  return "theme";
        case CatalogKind::Layout: return "layout";
        default:                  return "keymap";
        }
    }

    bool Catalog::IsValidName(std::string_view name)
    {
        return ValidName(name);
    }

    std::string Catalog::DisplayName(CatalogKind kind, std::string_view name) const
    {
        if (const auto json = FileJson(kind, name); json && json->is_object())
        {
            if (const auto shown = json->find("displayName"); shown != json->end() && shown->is_string())
            {
                if (auto text = shown->get<std::string>(); !text.empty())
                    return text;
            }
        }
        std::string text(name);
        std::replace(text.begin(), text.end(), '-', ' ');
        std::replace(text.begin(), text.end(), '_', ' ');
        if (!text.empty() && text[0] >= 'a' && text[0] <= 'z')
            text[0] = static_cast<char>(text[0] - 'a' + 'A');
        return text;
    }

    std::filesystem::path Catalog::UserFile(CatalogKind kind, std::string_view name) const
    {
        return m_userFolder / FolderName(kind) / (Common::ToUtf16(name) + L".json");
    }

    AssetBase Catalog::AssetBaseOf(CatalogKind kind, std::string_view name) const
    {
        if (!IsUserFile(kind, name))
        {
            if (const auto file = PackageFile(kind, name))
                return AssetBase{file->parent_path(), file->parent_path().parent_path()};
        }
        return AssetBase{m_userFolder / FolderName(kind), {}};
    }

    std::filesystem::path Catalog::PackagesFolder() const
    {
        return m_userFolder.empty() ? std::filesystem::path() : m_userFolder / L"packages";
    }

    std::vector<std::filesystem::path> Catalog::PackageFolders() const
    {
        std::vector<std::filesystem::path> folders;
        if (m_userFolder.empty())
            return folders;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(PackagesFolder(), error))
        {
            // ".install-..." and ".old-..." are an install in progress.
            if (entry.is_directory(error) && !entry.path().filename().wstring().starts_with(L"."))
                folders.push_back(entry.path());
        }
        std::sort(folders.begin(), folders.end());
        return folders;
    }

    std::optional<std::filesystem::path> Catalog::PackageFile(CatalogKind kind, std::string_view name) const
    {
        if (!ValidName(name) || IsBuiltIn(kind, name))
            return std::nullopt;
        std::error_code error;
        const auto fileName = Common::ToUtf16(name) + L".json";
        for (const auto& folder : PackageFolders())
        {
            auto file = folder / FolderName(kind) / fileName;
            if (std::filesystem::is_regular_file(file, error))
                return file;
        }
        return std::nullopt;
    }

    bool Catalog::IsReadOnly(CatalogKind kind, std::string_view name) const
    {
        return IsBuiltIn(kind, name) || (!IsUserFile(kind, name) && PackageFile(kind, name));
    }

    bool Catalog::IsUserFile(CatalogKind kind, std::string_view name) const
    {
        std::error_code error;
        return !m_userFolder.empty() && ValidName(name) && !IsBuiltIn(kind, name) &&
               std::filesystem::is_regular_file(UserFile(kind, name), error);
    }

    std::optional<Json> Catalog::FileJson(CatalogKind kind, std::string_view name,
                                          std::vector<ValidationIssue>* out) const
    {
        std::vector<ValidationIssue> issues;
        auto json = ReadFile(kind, name, issues);
        Append(out, issues);
        return json;
    }

    std::optional<Json> Catalog::ResolvedJson(CatalogKind kind, std::string_view name,
                                              std::vector<ValidationIssue>* out) const
    {
        std::vector<ValidationIssue> issues;
        std::vector<std::string> chain{std::string(name)};
        std::optional<Json> json;
        if (kind == CatalogKind::Keymap)
        {
            if (auto keymap = ResolveKeymap(name, chain, issues))
            {
                KeymapDocument document;
                document.keymap = std::move(*keymap);
                document.name   = std::string(name);
                if (auto file = ReadFile(kind, name, issues))
                    document.displayName = file->value("displayName", std::string());
                json = KeymapDocumentToJson(document);
            }
        }
        else
        {
            json = ResolveJson(kind, name, chain, issues);
        }
        if (json)
        {
            json->erase("basedOn");
            (*json)["name"] = std::string(name);
        }
        Append(out, issues);
        return json;
    }

    bool Catalog::IsBuiltIn(CatalogKind kind, std::string_view name)
    {
        return FindBuiltIn(kind, name) != nullptr;
    }

    std::vector<std::string> Catalog::Names(CatalogKind kind) const
    {
        std::vector<std::string> names;
        for (const auto& file : BuiltIns(kind))
        {
            names.emplace_back(file.name);
        }
        if (m_userFolder.empty())
        {
            return names;
        }

        std::vector<std::string> user;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(m_userFolder / FolderName(kind), error))
        {
            const auto& path = entry.path();
            if (!entry.is_regular_file(error) || path.extension() != L".json")
            {
                continue;
            }
            std::string name = Common::ToUtf8(path.stem().wstring());
            if (ValidName(name) && !IsBuiltIn(kind, name))
            {
                user.push_back(std::move(name));
            }
        }
        std::sort(user.begin(), user.end());
        names.insert(names.end(), user.begin(), user.end());

        std::vector<std::string> packaged;
        for (const auto& folder : PackageFolders())
        {
            for (const auto& entry : std::filesystem::directory_iterator(folder / FolderName(kind), error))
            {
                if (!entry.is_regular_file(error) || entry.path().extension() != L".json")
                    continue;
                std::string name = Common::ToUtf8(entry.path().stem().wstring());
                if (ValidName(name) && std::find(names.begin(), names.end(), name) == names.end() &&
                    std::find(packaged.begin(), packaged.end(), name) == packaged.end())
                    packaged.push_back(std::move(name));
            }
        }
        std::sort(packaged.begin(), packaged.end());
        names.insert(names.end(), packaged.begin(), packaged.end());
        return names;
    }

    bool Catalog::Exists(CatalogKind kind, std::string_view name) const
    {
        const auto names = Names(kind);
        return std::find(names.begin(), names.end(), name) != names.end();
    }

    std::optional<Json> Catalog::ReadFile(CatalogKind kind, std::string_view name,
                                          std::vector<ValidationIssue>& issues) const
    {
        if (!ValidName(name))
        {
            Add(issues, Severity::Error, std::format("\"{}\" isn't a valid {} name", name, KindName(kind)));
            return std::nullopt;
        }

        std::filesystem::path userFile;
        if (!m_userFolder.empty())
        {
            userFile = m_userFolder / FolderName(kind) / (Common::ToUtf16(name) + L".json");
        }
        std::error_code error;
        const bool userFileExists = !userFile.empty() && std::filesystem::is_regular_file(userFile, error);

        if (const BuiltInFile* builtIn = FindBuiltIn(kind, name))
        {
            if (userFileExists)
            {
                Add(issues, Severity::Warning,
                    std::format("{}/{}.json is ignored: \"{}\" is a built-in {}; give your copy another name",
                                FolderName(kind), name, name, KindName(kind)));
            }
            auto parsed = Settings::ParseJson(builtIn->json);
            if (!parsed)
            {
                Add(issues, Severity::Error, std::format("Built-in {} \"{}\": {}", KindName(kind), name, parsed.error));
                return std::nullopt;
            }
            return std::move(parsed.value);
        }

        if (!userFileExists)
        {
            const auto packaged = PackageFile(kind, name);
            if (!packaged)
            {
                Add(issues, Severity::Warning, std::format("There's no {} called \"{}\"", KindName(kind), name));
                return std::nullopt;
            }
            userFile = *packaged;
        }
        const auto text = Settings::ReadTextFile(userFile);
        if (!text)
        {
            Add(issues, Severity::Error, std::format("Couldn't read {}/{}.json", FolderName(kind), name));
            return std::nullopt;
        }
        auto parsed = Settings::ParseJson(*text);
        if (!parsed || !parsed.value->is_object())
        {
            Add(issues, Severity::Error,
                std::format("{}/{}.json: {}", FolderName(kind), name,
                            parsed ? std::string("expected a JSON object") : parsed.error));
            return std::nullopt;
        }
        return std::move(parsed.value);
    }

    std::optional<Json> Catalog::ResolveJson(CatalogKind kind, std::string_view name, std::vector<std::string>& chain,
                                             std::vector<ValidationIssue>& issues) const
    {
        auto json = ReadFile(kind, name, issues);
        if (!json)
        {
            return std::nullopt;
        }
        // File references are relative to the file they're written in, so make them absolute
        // before merging with a base from another folder.
        if (kind != CatalogKind::Keymap && !IsBuiltIn(kind, name))
            AbsolutizeFileReferences(*json, AssetBaseOf(kind, name), issues,
                                     std::format("{}/{}.json", FolderName(kind), name));
        const std::string base = BasedOn(*json);
        if (base.empty())
        {
            return json;
        }
        if (std::find(chain.begin(), chain.end(), base) != chain.end())
        {
            Add(issues, Severity::Error,
                std::format("{} \"{}\" is based on \"{}\", which leads back to itself", KindName(kind), name, base));
            return json;
        }
        if (static_cast<int>(chain.size()) >= kMaxDepth)
        {
            Add(issues, Severity::Error,
                std::format("{} \"{}\": \"basedOn\" goes more than {} levels deep", KindName(kind), name, kMaxDepth));
            return json;
        }
        chain.push_back(base);
        auto baseJson = ResolveJson(kind, base, chain, issues);
        chain.pop_back();
        if (baseJson)
        {
            return Settings::MergeJson(*baseJson, *json);
        }
        return json;
    }

    std::optional<Input::Keymap> Catalog::ResolveKeymap(std::string_view name, std::vector<std::string>& chain,
                                                        std::vector<ValidationIssue>& issues) const
    {
        const auto json = ReadFile(CatalogKind::Keymap, name, issues);
        if (!json)
        {
            return std::nullopt;
        }
        KeymapDocument document = ParseKeymapDocument(*json, &issues);
        document.name           = std::string(name);
        document.keymap.name    = document.name;

        const std::string& base = document.basedOn;
        if (base.empty())
        {
            return document.keymap;
        }
        if (std::find(chain.begin(), chain.end(), base) != chain.end())
        {
            Add(issues, Severity::Error,
                std::format("keymap \"{}\" is based on \"{}\", which leads back to itself", name, base));
            return document.keymap;
        }
        if (static_cast<int>(chain.size()) >= kMaxDepth)
        {
            Add(issues, Severity::Error,
                std::format("keymap \"{}\": \"basedOn\" goes more than {} levels deep", name, kMaxDepth));
            return document.keymap;
        }
        chain.push_back(base);
        const auto baseKeymap = ResolveKeymap(base, chain, issues);
        chain.pop_back();
        return baseKeymap ? MergeKeymaps(*baseKeymap, document) : document.keymap;
    }

    ThemeDocument Catalog::LoadTheme(std::string_view name, std::vector<ValidationIssue>* out) const
    {
        std::vector<ValidationIssue> issues;
        std::vector<std::string> chain{std::string(name)};
        auto json = ResolveJson(CatalogKind::Theme, name, chain, issues);
        if (!json)
        {
            Add(issues, Severity::Warning, std::format("Using the \"{}\" theme instead", kDefaultTheme));
            chain = {std::string(kDefaultTheme)};
            json  = ResolveJson(CatalogKind::Theme, kDefaultTheme, chain, issues);
        }
        ThemeDocument theme = ParseTheme(json.value_or(Json::object()), &issues);
        Append(out, issues);
        return theme;
    }

    LayoutDefinition Catalog::LoadLayout(std::string_view name, std::vector<ValidationIssue>* out) const
    {
        std::vector<ValidationIssue> issues;
        std::vector<std::string> chain{std::string(name)};
        auto json = ResolveJson(CatalogKind::Layout, name, chain, issues);
        if (!json)
        {
            Add(issues, Severity::Warning, std::format("Using the \"{}\" layout instead", kDefaultLayout));
            chain = {std::string(kDefaultLayout)};
            json  = ResolveJson(CatalogKind::Layout, kDefaultLayout, chain, issues);
        }
        const auto components   = Components(&issues);
        LayoutDefinition layout = ParseLayout(json.value_or(Json::object()), &issues, &components);
        Append(out, issues);
        return layout;
    }

    // Reusable template parts: <folder>/components/<name>.json.
    std::map<std::string, Json> Catalog::Components(std::vector<ValidationIssue>* issues) const
    {
        std::map<std::string, Json> components;
        if (m_userFolder.empty())
            return components;
        // The user's first, then packages' (emplace keeps the first of each name).
        std::vector<std::filesystem::path> folders{m_userFolder / L"components"};
        for (const auto& package : PackageFolders())
            folders.push_back(package / L"components");
        for (const auto& folder : folders)
            LoadComponents(folder, components, issues);
        return components;
    }

    void Catalog::LoadComponents(const std::filesystem::path& folder, std::map<std::string, Json>& components,
                                 std::vector<ValidationIssue>* issues) const
    {
        const bool packaged = folder.parent_path() != m_userFolder;
        const AssetBase base{folder, packaged ? folder.parent_path() : std::filesystem::path()};
        std::error_code ignored;
        for (const auto& entry : std::filesystem::directory_iterator(folder, ignored))
        {
            if (entry.path().extension() != L".json")
                continue;
            const auto text = Settings::ReadTextFile(entry.path());
            auto parsed     = text ? Settings::ParseJson(*text) : Settings::JsonParseResult{};
            if (!parsed)
            {
                if (issues)
                    Add(*issues, Severity::Warning,
                        "components/" + Common::ToUtf8(entry.path().filename().wstring()) + ": " + parsed.error);
                continue;
            }
            std::vector<ValidationIssue> fileIssues;
            AbsolutizeFileReferences(*parsed.value, base, fileIssues,
                                     "components/" + Common::ToUtf8(entry.path().filename().wstring()));
            if (issues)
                issues->insert(issues->end(), fileIssues.begin(), fileIssues.end());
            components.emplace(Common::ToUtf8(entry.path().stem().wstring()), *parsed.value);
        }
    }

    Input::Keymap Catalog::LoadKeymap(std::string_view name, std::vector<ValidationIssue>* out) const
    {
        std::vector<ValidationIssue> issues;
        std::vector<std::string> chain{std::string(name)};
        auto keymap = ResolveKeymap(name, chain, issues);
        if (!keymap)
        {
            Add(issues, Severity::Warning, std::format("Using the \"{}\" keymap instead", kDefaultKeymap));
            chain  = {std::string(kDefaultKeymap)};
            keymap = ResolveKeymap(kDefaultKeymap, chain, issues);
        }
        Append(out, issues);
        return keymap.value_or(Input::Keymap{});
    }
}
