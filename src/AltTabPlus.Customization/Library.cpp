#include "Library.h"

#include <format>
#include <cstring>
#include <fstream>
#include <system_error>

#include "AltTabPlus.Common/StringConvert.h"
#include "Background.h"
#include "Schemas.h"

namespace AltTabPlus::Customization
{
    using Severity = ValidationIssue::Severity;

    namespace
    {
        void SetError(std::string* error, std::string message)
        {
            if (error)
                *error = std::move(message);
        }

        // Checks a document with its kind's loader; keymaps also check their bindings parse.
        std::vector<ValidationIssue> Check(CatalogKind kind, const Json& document)
        {
            std::vector<ValidationIssue> issues;
            switch (kind)
            {
            case CatalogKind::Theme:  ParseTheme(document, &issues); break;
            case CatalogKind::Layout: ParseLayout(document, &issues); break;
            default:                  ParseKeymapDocument(document, &issues); break;
            }
            return issues;
        }
    }

    std::string SanitizeName(std::string_view text, std::string_view fallback)
    {
        std::string name;
        for (const char c : text)
        {
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                name.push_back(c);
            else if (c >= 'A' && c <= 'Z')
                name.push_back(static_cast<char>(c - 'A' + 'a'));
            else if (!name.empty() && name.back() != '-')
                name.push_back('-'); // spaces, punctuation and non-ASCII become one dash
        }
        while (!name.empty() && name.back() == '-')
            name.pop_back();
        if (name.size() > 64)
            name.resize(64);
        return name.empty() ? std::string(fallback) : name;
    }

    std::string UniqueName(const Catalog& catalog, CatalogKind kind, std::string_view wanted)
    {
        const std::string base = SanitizeName(wanted);
        if (!catalog.Exists(kind, base) && !catalog.IsUserFile(kind, base))
            return base;
        for (int n = 2;; ++n)
        {
            std::string candidate = std::format("{}-{}", base.substr(0, 60), n);
            if (!catalog.Exists(kind, candidate) && !catalog.IsUserFile(kind, candidate))
                return candidate;
        }
    }

    bool SaveUserFile(const Catalog& catalog, CatalogKind kind, std::string_view name, Json document,
                      std::string* error)
    {
        if (!Catalog::IsValidName(name) || Catalog::IsBuiltIn(kind, name))
        {
            SetError(error, std::format("\"{}\" can't be used as a {} name", name, Catalog::KindName(kind)));
            return false;
        }
        if (catalog.UserFolder().empty() || !document.is_object())
        {
            SetError(error, "Nothing to save");
            return false;
        }
        // "$schema" and "version" first, so the file reads well and editors pick up the schema.
        Json ordered;
        ordered["$schema"] = SchemaLink(Catalog::KindName(kind));
        ordered["version"] = document.value("version", 1);
        ordered["name"]    = std::string(name);
        for (auto it = document.begin(); it != document.end(); ++it)
        {
            if (it.key() != "$schema" && it.key() != "version" && it.key() != "name")
                ordered[it.key()] = it.value();
        }
        const auto path = catalog.UserFile(kind, name);
        std::error_code ignored;
        std::filesystem::create_directories(path.parent_path(), ignored);
        return Settings::WriteTextFileAtomic(path, Settings::DumpJson(ordered), error);
    }

    ImportResult ImportDocument(const Catalog& catalog, CatalogKind kind, const Json& document,
                                std::string_view suggestedName, bool replace)
    {
        ImportResult result;
        const std::string_view kindName = Catalog::KindName(kind);
        if (!document.is_object())
        {
            result.error = std::format("This isn't a {} file (it must be a JSON object)", kindName);
            return result;
        }
        result.issues = Check(kind, document);
        for (const auto& issue : result.issues)
        {
            if (issue.severity == Severity::Error)
            {
                result.error = std::format("This {} has mistakes: {} {}", kindName, issue.path, issue.message);
                return result;
            }
        }
        const std::string base = document.value("basedOn", std::string());
        if (!base.empty() && !catalog.Exists(kind, base))
        {
            result.error =
                std::format("This {} is based on \"{}\", which you don't have. Import that first.", kindName, base);
            return result;
        }

        std::string wanted = document.value("name", std::string());
        if (wanted.empty())
            wanted = std::string(suggestedName);
        std::string name = SanitizeName(wanted);
        if (Catalog::IsBuiltIn(kind, name) || (!replace && catalog.IsUserFile(kind, name)))
            name = UniqueName(catalog, kind, name);
        if (!base.empty() && base == name)
        {
            result.error = std::format("This {} is based on itself", kindName);
            return result;
        }

        Json copy = document;
        if (!copy.contains("displayName") || copy.value("displayName", std::string()).empty())
            copy["displayName"] = wanted;
        std::string error;
        if (!SaveUserFile(catalog, kind, name, std::move(copy), &error))
        {
            result.error = error.empty() ? "Couldn't save the file" : error;
            return result;
        }
        result.name = std::move(name);
        return result;
    }

    ImportResult ImportFile(const Catalog& catalog, CatalogKind kind, const std::filesystem::path& source, bool replace)
    {
        ImportResult result;
        const auto text = Settings::ReadTextFile(source);
        if (!text)
        {
            result.error = "Couldn't read the file";
            return result;
        }
        auto parsed = Settings::ParseJson(*text);
        if (!parsed)
        {
            result.error = "This file isn't valid JSON: " + parsed.error;
            return result;
        }
        return ImportDocument(catalog, kind, *parsed.value, Common::ToUtf8(source.stem().wstring()), replace);
    }

    std::optional<Json> ExportDocument(const Catalog& catalog, CatalogKind kind, std::string_view name,
                                       std::string* error)
    {
        std::vector<ValidationIssue> issues;
        auto file = catalog.FileJson(kind, name, &issues);
        if (!file)
        {
            SetError(error, std::format("There's no {} called \"{}\"", Catalog::KindName(kind), name));
            return std::nullopt;
        }
        const std::string base = file->value("basedOn", std::string());
        Json exported;
        if (catalog.IsUserFile(kind, name) && (base.empty() || Catalog::IsBuiltIn(kind, base)))
        {
            exported = std::move(*file);
        }
        else
        {
            auto resolved = catalog.ResolvedJson(kind, name, &issues);
            if (!resolved)
            {
                SetError(error, std::format("\"{}\" couldn't be loaded", name));
                return std::nullopt;
            }
            exported = std::move(*resolved);
        }
        exported.erase("$schema"); // a local link means nothing on another PC
        exported["name"] = std::string(name);
        return exported;
    }

    bool ExportFile(const Catalog& catalog, CatalogKind kind, std::string_view name,
                    const std::filesystem::path& destination, std::string* error)
    {
        const auto document = ExportDocument(catalog, kind, name, error);
        return document && Settings::WriteTextFileAtomic(destination, Settings::DumpJson(*document), error);
    }

    namespace
    {
        bool SameContent(const std::filesystem::path& a, const std::filesystem::path& b)
        {
            std::error_code ec;
            if (std::filesystem::file_size(a, ec) != std::filesystem::file_size(b, ec) || ec)
                return false;
            std::ifstream fa(a, std::ios::binary);
            std::ifstream fb(b, std::ios::binary);
            char ba[64 * 1024];
            char bb[64 * 1024];
            while (fa && fb)
            {
                fa.read(ba, sizeof(ba));
                fb.read(bb, sizeof(bb));
                if (fa.gcount() != fb.gcount() || std::memcmp(ba, bb, static_cast<std::size_t>(fa.gcount())) != 0)
                    return false;
            }
            return fa.eof() && fb.eof();
        }
    }

    std::optional<std::string> ImportAsset(const Catalog& catalog, CatalogKind kind,
                                           const std::filesystem::path& source, std::string* error)
    {
        std::error_code ec;
        const auto size = std::filesystem::file_size(source, ec);
        if (ec || !std::filesystem::is_regular_file(source, ec))
        {
            SetError(error, "The file couldn't be read");
            return std::nullopt;
        }
        if (size > kMaxMediaFileBytes)
        {
            SetError(error, std::format("The file is {} MB; backgrounds can be at most {} MB", size / (1024 * 1024),
                                        kMaxMediaFileBytes / (1024 * 1024)));
            return std::nullopt;
        }
        std::uint8_t header[32]{};
        {
            std::ifstream in(source, std::ios::binary);
            in.read(reinterpret_cast<char*>(header), sizeof(header));
        }
        const MediaType type = SniffMedia(header);
        if (type == MediaType::Unknown)
        {
            SetError(error, "That isn't a picture or video AltTab+ can show (PNG, JPEG, BMP, GIF, WebP, ICO, MP4 or "
                            "WebM)");
            return std::nullopt;
        }
        const auto folder = catalog.UserFolder() / Catalog::FolderName(kind) / L"assets";
        std::filesystem::create_directories(folder, ec);
        std::string extension = Common::ToUtf8(source.extension().wstring());
        for (auto& c : extension)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (extension.empty() || extension.size() > 6 ||
            extension.find_first_not_of(".abcdefghijklmnopqrstuvwxyz0123456789") != std::string::npos)
            extension = "." + std::string(MediaTypeName(type));
        const std::string stem = SanitizeName(Common::ToUtf8(source.stem().wstring()), "background");
        for (int n = 1; n < 1000; ++n)
        {
            const std::string name = n == 1 ? stem + extension : std::format("{}-{}{}", stem, n, extension);
            const auto destination = folder / Common::ToUtf16(name);
            if (std::filesystem::exists(destination, ec))
            {
                if (SameContent(source, destination))
                    return "assets/" + name;
                continue;
            }
            if (!std::filesystem::copy_file(source, destination, ec) || ec)
            {
                SetError(error, std::format("The file couldn't be copied: {}", ec.message()));
                return std::nullopt;
            }
            return "assets/" + name;
        }
        SetError(error, "Too many files with that name");
        return std::nullopt;
    }
}
