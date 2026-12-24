#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Commands.h"
#include "KeyChord.h"

namespace AltTabPlus::Input
{
    // One shortcut → command entry, as written in a keymap (by command id).
    struct Binding
    {
        KeyChord chord;
        std::string command;
    };

    // A named set of bindings. A command can have several chords.
    // The scope of each binding comes from its command.
    struct Keymap
    {
        std::string name;
        std::vector<Binding> bindings;

        // Adds a binding from chord text. Returns false (and adds nothing) if the text doesn't parse.
        bool Add(std::string_view chordText, std::string_view commandId);
    };

    struct KeymapProblem
    {
        enum class Kind
        {
            UnknownCommand,   // error: binding skipped
            InvalidChord,     // error: binding skipped
            Conflict,         // error: chord overlaps an earlier binding in the same scope; later one skipped
            ReservedBySystem, // error: Windows never lets apps see this chord; binding skipped
            OverridesSystem,  // warning: replaces a Windows shortcut; binding kept
        };
        Kind kind;
        std::size_t binding;              // index into Keymap::bindings
        std::optional<std::size_t> other; // the earlier binding, for Conflict
        std::string message;

        bool IsError() const noexcept { return kind != Kind::OverridesSystem; }
    };

    // A binding resolved against a command registry.
    struct ResolvedBinding
    {
        KeyChord chord;
        CommandIndex command = kNoCommand;
        CommandScope scope   = CommandScope::Global;
        std::uint32_t flags  = CommandFlags::None;
    };

    // A validated keymap ready for lookups. Global bindings feed the keyboard hook's swallow
    // table; while-open bindings are looked up by the engine while the switcher is showing.
    class CompiledKeymap
    {
    public:
        // Bindings with errors are skipped and reported in `problems` (if given).
        static CompiledKeymap Compile(const Keymap& keymap, const CommandRegistry& registry,
                                      std::vector<KeymapProblem>* problems = nullptr);

        const std::vector<ResolvedBinding>& Global() const noexcept { return m_global; }
        const std::vector<ResolvedBinding>& WhileOpen() const noexcept { return m_whileOpen; }

        // The command for a key pressed while the switcher is open. Families held in `anchor`
        // (the modifiers of the chord that opened the switcher) are ignored, so "Tab" matches
        // while Alt is still held. Returns kNoCommand if nothing matches.
        CommandIndex LookupWhileOpen(std::uint8_t vk, const ModifierState& held, const ModifierSpec& anchor) const;

        // Every chord bound to a command (for menus and the cheat sheet).
        std::vector<KeyChord> ChordsFor(CommandIndex command) const;

    private:
        std::vector<ResolvedBinding> m_global;
        std::vector<ResolvedBinding> m_whileOpen;
    };

    // Checks a keymap without compiling it.
    std::vector<KeymapProblem> ValidateKeymap(const Keymap& keymap, const CommandRegistry& registry);

    struct SystemShortcut
    {
        const char* chord;
        const char* description;
        bool reserved; // true: Windows never delivers it to apps
    };

    // If `chord` collides with a built-in Windows shortcut, returns it.
    std::optional<SystemShortcut> FindSystemShortcut(const KeyChord& chord);

    // The default keymap, reproducing Windows' Alt+Tab plus this app's own actions.
    Keymap DefaultWindowsKeymap();

    // Win+Tab and Win+Shift+Tab open the switcher like Alt+Tab (setting input.winTab), unless the
    // keymap uses them already.
    void AddWinTab(Keymap& keymap);

    // Registers a global command for each direct app shortcut ("app.focus:<app>") and profile
    // shortcut ("profile.set:<name>") in `keymap` that isn't registered yet. Returns the ones it added.
    std::vector<CommandIndex> RegisterAppCommands(CommandRegistry& registry, const Keymap& keymap);
}
