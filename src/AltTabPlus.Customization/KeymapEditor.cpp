#include "KeymapEditor.h"

#include <Windows.h>

#include <algorithm>
#include <set>

#include "BuiltIns.h"
#include "Library.h"

namespace AltTabPlus::Customization
{
    using Input::Binding;
    using Input::CommandScope;
    using Input::KeyChord;

    namespace
    {
        std::set<std::string> CommandsOn(const Input::Keymap& keymap, const KeyChord& chord)
        {
            std::set<std::string> commands;
            for (const auto& binding : keymap.bindings)
            {
                if (binding.chord == chord)
                    commands.insert(binding.command);
            }
            return commands;
        }

        bool SameBindings(const Input::Keymap& a, const Input::Keymap& b)
        {
            const auto key = [](const Binding& binding)
            { return std::make_pair(Input::FormatChord(binding.chord), binding.command); };
            std::vector<std::pair<std::string, std::string>> left, right;
            for (const auto& binding : a.bindings)
                left.push_back(key(binding));
            for (const auto& binding : b.bindings)
                right.push_back(key(binding));
            std::sort(left.begin(), left.end());
            std::sort(right.begin(), right.end());
            return left == right;
        }
    }

    KeymapEditor::KeymapEditor(const Catalog& catalog, const Input::CommandRegistry& registry, std::string keymapName)
        : m_catalog(catalog), m_registry(registry), m_name(std::move(keymapName))
    {
        if (!m_catalog.Exists(CatalogKind::Keymap, m_name))
            m_name = std::string(kDefaultKeymap);
        m_builtIn       = m_catalog.IsReadOnly(CatalogKind::Keymap, m_name);
        const auto file = m_catalog.FileJson(CatalogKind::Keymap, m_name);
        m_displayName   = file ? file->value("displayName", m_name) : m_name;
        m_original      = m_catalog.LoadKeymap(m_name);
        m_edited        = m_original;
        if (m_builtIn)
        {
            m_basedOn = m_name;
            m_base    = m_original;
        }
        else
        {
            m_basedOn = file ? file->value("basedOn", std::string()) : std::string();
            if (!m_basedOn.empty())
                m_base = m_catalog.LoadKeymap(m_basedOn);
        }
        Input::RegisterAppCommands(m_registry, m_edited);
        Input::RegisterAppCommands(m_registry, m_base);
    }

    std::vector<KeyChord> KeymapEditor::ChordsFor(std::string_view command) const
    {
        std::vector<KeyChord> chords;
        for (const auto& binding : m_edited.bindings)
        {
            if (binding.command == command)
                chords.push_back(binding.chord);
        }
        return chords;
    }

    std::vector<std::string> KeymapEditor::AppCommands() const
    {
        std::vector<std::string> commands;
        for (const auto& binding : m_edited.bindings)
        {
            if (Input::AppFocusTarget(binding.command) &&
                std::find(commands.begin(), commands.end(), binding.command) == commands.end())
                commands.push_back(binding.command);
        }
        return commands;
    }

    std::vector<ShortcutProblem> KeymapEditor::Check(const KeyChord& chord, std::string_view command) const
    {
        std::vector<ShortcutProblem> problems;
        if (!chord.IsValid())
        {
            problems.push_back({true, "Press a key"});
            return problems;
        }
        const auto index         = m_registry.Find(command);
        const bool app           = Input::AppFocusTarget(command).has_value();
        const CommandScope scope = index ? m_registry.Info(*index).scope : CommandScope::Global;
        if (!index && !app)
        {
            problems.push_back({true, "Unknown command \"" + std::string(command) + "\""});
            return problems;
        }

        for (const auto& binding : m_edited.bindings)
        {
            const auto other = m_registry.Find(binding.command);
            if (!other || m_registry.Info(*other).scope != scope)
                continue;
            if (binding.command == command && binding.chord == chord)
            {
                problems.push_back({true, "It's already assigned to this"});
            }
            else if (binding.command != command && Input::ChordsOverlap(binding.chord, chord))
            {
                problems.push_back({true, Input::FormatChord(binding.chord) + " already does \"" +
                                              m_registry.Info(*other).displayName + "\""});
            }
        }

        if (scope == CommandScope::Global)
        {
            if (const auto system = Input::FindSystemShortcut(chord))
            {
                if (system->reserved)
                    problems.push_back({true, std::string("Windows keeps this for itself: ") + system->description});
                else
                    problems.push_back(
                        {false, std::string("This replaces a Windows shortcut: ") + system->description});
            }
        }
        else
        {
            const bool plain = chord.modifiers == Input::ModifierSpec{} && chord.holdKey == 0;
            const bool typed = (chord.key >= 'A' && chord.key <= 'Z') || (chord.key >= '0' && chord.key <= '9');
            if (plain && typed)
                problems.push_back({false, "Typing this key will no longer search for it"});
        }
        return problems;
    }

    bool KeymapEditor::Add(const KeyChord& chord, std::string_view command)
    {
        if (Input::AppFocusTarget(command) && !m_registry.Find(command))
        {
            Input::Keymap app;
            app.bindings.push_back({chord, std::string(command)});
            Input::RegisterAppCommands(m_registry, app);
        }
        const auto problems = Check(chord, command);
        if (std::any_of(problems.begin(), problems.end(), [](const ShortcutProblem& p) { return p.error; }))
            return false;
        m_edited.bindings.push_back({chord, std::string(command)});
        return true;
    }

    void KeymapEditor::Remove(const KeyChord& chord, std::string_view command)
    {
        std::erase_if(m_edited.bindings,
                      [&](const Binding& binding) { return binding.chord == chord && binding.command == command; });
    }

    void KeymapEditor::RemoveCommand(std::string_view command)
    {
        std::erase_if(m_edited.bindings, [&](const Binding& binding) { return binding.command == command; });
    }

    void KeymapEditor::ResetCommand(std::string_view command)
    {
        RemoveCommand(command);
        for (const auto& binding : m_base.bindings)
        {
            if (binding.command != command)
                continue;
            // A base chord now used by another command stays with that one.
            const bool taken = std::any_of(m_edited.bindings.begin(), m_edited.bindings.end(),
                                           [&](const Binding& other) { return other.chord == binding.chord; });
            if (!taken)
                m_edited.bindings.push_back(binding);
        }
    }

    bool KeymapEditor::IsDefault(std::string_view command) const
    {
        const auto chords = [&](const Input::Keymap& keymap)
        {
            std::vector<std::string> list;
            for (const auto& binding : keymap.bindings)
            {
                if (binding.command == command)
                    list.push_back(Input::FormatChord(binding.chord));
            }
            std::sort(list.begin(), list.end());
            return list;
        };
        return chords(m_edited) == chords(m_base);
    }

    bool KeymapEditor::Modified() const
    {
        return !SameBindings(m_edited, m_original);
    }

    KeymapDocument KeymapEditor::Difference(const Input::Keymap& base, const Input::Keymap& edited)
    {
        // A chord whose commands differ between base and edited is either rebound (all of
        // edited's bindings for it are written, which replaces the base's) or removed.
        KeymapDocument document;
        std::vector<KeyChord> seen;
        const auto consider = [&](const KeyChord& chord)
        {
            if (std::find(seen.begin(), seen.end(), chord) != seen.end())
                return;
            seen.push_back(chord);
            const auto before = CommandsOn(base, chord);
            const auto after  = CommandsOn(edited, chord);
            if (before == after)
                return;
            if (after.empty())
            {
                document.remove.push_back(chord);
                return;
            }
            for (const auto& binding : edited.bindings)
            {
                if (binding.chord == chord)
                    document.keymap.bindings.push_back(binding);
            }
        };
        for (const auto& binding : base.bindings)
            consider(binding.chord);
        for (const auto& binding : edited.bindings)
            consider(binding.chord);
        return document;
    }

    std::optional<std::string> KeymapEditor::Save(std::string* error)
    {
        std::string name        = m_name;
        std::string displayName = m_displayName;
        if (m_builtIn)
        {
            name        = UniqueName(m_catalog, CatalogKind::Keymap, m_name + "-custom");
            displayName = m_displayName + " (custom)";
        }
        KeymapDocument document = m_basedOn.empty() ? KeymapDocument{} : Difference(m_base, m_edited);
        if (m_basedOn.empty())
            document.keymap.bindings = m_edited.bindings;
        document.name        = name;
        document.displayName = displayName;
        document.basedOn     = m_basedOn;
        if (!SaveUserFile(m_catalog, CatalogKind::Keymap, name, KeymapDocumentToJson(document), error))
            return std::nullopt;

        m_name        = name;
        m_displayName = displayName;
        m_builtIn     = false;
        m_original    = m_edited;
        return name;
    }
}
