#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/Keymap.h"
#include "Catalog.h"

namespace AltTabPlus::Customization
{
    struct ShortcutProblem
    {
        bool error = false; // true: can't be used; false: a warning worth showing
        std::string message;
    };

    // The model behind the settings window's shortcut editor: the
    // bindings of one keymap, edited in memory, with conflict checks before a chord is added and
    // saving as a user keymap. Editing a built-in keymap saves a new "<name>-custom" keymap based
    // on it; editing a user keymap rewrites it. Either way only the differences from the base are
    // written ("bindings" and "remove"), so later changes to the base still come through. Pure;
    // reads files only on construction and Save. One thread.
    class KeymapEditor
    {
    public:
        KeymapEditor(const Catalog& catalog, const Input::CommandRegistry& registry, std::string keymapName);

        const std::string& Name() const noexcept { return m_name; }
        // A built-in or a package item: saving makes a "-custom" copy based on it.
        bool IsBuiltIn() const noexcept { return m_builtIn; }
        const Input::Keymap& Edited() const noexcept { return m_edited; }
        // Every command, including this keymap's direct app shortcuts.
        const Input::CommandRegistry& Commands() const noexcept { return m_registry; }

        std::vector<Input::KeyChord> ChordsFor(std::string_view command) const;
        // The "app.focus:…" commands this keymap binds, in binding order.
        std::vector<std::string> AppCommands() const;

        // Why `chord` can't (errors) or perhaps shouldn't (warnings) be bound to `command`:
        // it's already used in the same scope, Windows reserves it, it replaces a Windows
        // shortcut, or (while open) a plain letter stops typing that letter into search.
        std::vector<ShortcutProblem> Check(const Input::KeyChord& chord, std::string_view command) const;

        // Adds a binding (registering an app.focus command if needed). False if `Check` finds an
        // error or the command is unknown.
        bool Add(const Input::KeyChord& chord, std::string_view command);
        void Remove(const Input::KeyChord& chord, std::string_view command);
        void RemoveCommand(std::string_view command); // every chord of it (e.g. an app shortcut)
        // Back to the chords the base keymap has for it.
        void ResetCommand(std::string_view command);
        bool IsDefault(std::string_view command) const;

        bool Modified() const;
        // Writes the changes; returns the keymap name to select in settings.
        std::optional<std::string> Save(std::string* error = nullptr);

        // The keymap document that turns `base` into `edited`: what Save writes. Exposed for tests.
        static KeymapDocument Difference(const Input::Keymap& base, const Input::Keymap& edited);

    private:
        Catalog m_catalog; // a copy (just a folder path): callers often pass a temporary
        Input::CommandRegistry m_registry;
        std::string m_name;
        std::string m_displayName;
        std::string m_basedOn; // what a saved user keymap is based on ("" = nothing)
        bool m_builtIn = false;
        Input::Keymap m_base;     // what "reset" goes back to
        Input::Keymap m_original; // as loaded or last saved
        Input::Keymap m_edited;
    };
}
