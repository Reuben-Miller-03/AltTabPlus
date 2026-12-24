#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Catalog.h"

namespace AltTabPlus::Customization
{
    // Managing the user's own themes, layouts and keymaps: saving,
    // importing and exporting single files. Everything goes through the catalog's user folder;
    // built-ins are never written. File-system work only, no UI; any thread.

    // Turns any text into a valid catalog name: lower-case letters, digits and '-', at most 64
    // characters ("My Theme!" → "my-theme"). Never empty (falls back to `fallback`).
    std::string SanitizeName(std::string_view text, std::string_view fallback = "custom");

    // `wanted` if no built-in or user file has that name yet, otherwise "wanted-2", "wanted-3", …
    std::string UniqueName(const Catalog& catalog, CatalogKind kind, std::string_view wanted);

    // Writes a user file, setting its "name" and linking its "$schema". Refuses built-in names.
    bool SaveUserFile(const Catalog& catalog, CatalogKind kind, std::string_view name, Json document,
                      std::string* error = nullptr);

    struct ImportResult
    {
        std::optional<std::string> name;     // the name it was saved under; nullopt = not imported
        std::string error;                   // why it wasn't imported
        std::vector<ValidationIssue> issues; // everything the loader noticed (warnings are fine)
    };

    // Adds a theme/layout/keymap to the user folder after checking it loads without errors and
    // that what it's based on exists. Its name comes from its "name" field, else `suggestedName`
    // (e.g. the file name). A name taken by a built-in, or by a user file when `replace` is false,
    // gets a "-2" style suffix.
    ImportResult ImportDocument(const Catalog& catalog, CatalogKind kind, const Json& document,
                                std::string_view suggestedName, bool replace = false);
    ImportResult ImportFile(const Catalog& catalog, CatalogKind kind, const std::filesystem::path& source,
                            bool replace = false);

    // A self-contained copy to share: a file based on a built-in keeps its "basedOn" (it's
    // small and stays in step with app updates); a built-in, or a file based on another user
    // file, is exported with its whole chain merged in, since the recipient won't have it.
    std::optional<Json> ExportDocument(const Catalog& catalog, CatalogKind kind, std::string_view name,
                                       std::string* error = nullptr);
    bool ExportFile(const Catalog& catalog, CatalogKind kind, std::string_view name,
                    const std::filesystem::path& destination, std::string* error = nullptr);

    // Copies a picture or video the user picked into `<kind folder>/assets/` and returns the
    // reference to write in the file ("assets/sunset.jpg"), so backups and packages carry it.
    // Checks the content is a supported picture/video (by its bytes, not its extension) within
    // the size limit; the same file picked twice is reused, a different one with the same name
    // gets a "-2" style suffix.
    std::optional<std::string> ImportAsset(const Catalog& catalog, CatalogKind kind,
                                           const std::filesystem::path& source, std::string* error = nullptr);
}
