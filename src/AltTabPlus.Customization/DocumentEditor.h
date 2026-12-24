#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "Catalog.h"
#include "Layout.h"
#include "Theme.h"

namespace AltTabPlus::Customization
{
    // A field or value as words: "cardBackground" → "Card background". In English; the editors
    // translate it by "name.<value>".
    std::string PlainName(std::string_view value);

    // Every field and value name the theme and layout editors show, for the strings file.
    std::set<std::string> EditorNames();

    // The model behind the theme and layout editors: one theme's
    // or layout's own fields laid over what it's based on. Fields are addressed by JSON pointer
    // ("/colors/cardBackground",
    // "/shape/cardRadius", "/backdrop/type", "/dark/colors/text"). Editing a built-in saves a new
    // "<name>-custom" theme based on it; editing a user theme rewrites it. Only the theme's own
    // fields are written, so later changes to the base still come through. Pure apart from
    // construction and Save; one thread.
    class DocumentEditor
    {
    public:
        DocumentEditor(const Catalog& catalog, CatalogKind kind, std::string name);

        const std::string& Name() const noexcept { return m_name; }
        // A built-in or a package item: saving makes a "-custom" copy based on it.
        bool IsBuiltIn() const noexcept { return m_builtIn; }

        // The theme as it is now (base + own fields).
        Settings::Json Effective() const;
        ThemeDocument Theme() const { return ParseTheme(Effective()); }
        LayoutDefinition Layout() const { return ParseLayout(Effective()); }
        // The value at `pointer`: the theme's, its base's, or the default (null if there's no such field).
        Settings::Json Value(const std::string& pointer) const;
        // Whether the theme itself (not its base) sets it.
        bool IsOwn(const std::string& pointer) const;

        // Sets a field. Returns the problem if the theme would then not load cleanly (and
        // leaves it unchanged).
        std::optional<std::string> Set(const std::string& pointer, Settings::Json value);
        void Reset(const std::string& pointer); // back to the base's value

        // Themes: problems with the colours in light or dark mode: unreadable specs, cycles and text
        // below WCAG contrast (from ResolveTheme).
        std::vector<ValidationIssue> Check(bool dark, const SystemColors& system = {}) const;

        bool Modified() const { return m_own != m_saved; }
        std::optional<std::string> Save(std::string* error = nullptr);

    private:
        std::vector<ValidationIssue> Parse(const Settings::Json& json) const; // loader issues
        Settings::Json Full(const Settings::Json& json) const;                // every field, defaults filled in

        Catalog m_catalog; // a copy (just a folder path): callers often pass a temporary
        CatalogKind m_kind;
        std::string m_name;
        std::string m_displayName;
        std::string m_basedOn;
        bool m_builtIn        = false;
        Settings::Json m_base = Settings::Json::object(); // resolved base
        Settings::Json m_own  = Settings::Json::object(); // the theme's own fields
        Settings::Json m_saved;
    };
}
