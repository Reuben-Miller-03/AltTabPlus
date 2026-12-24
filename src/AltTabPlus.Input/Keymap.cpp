#include "Keymap.h"

#include <algorithm>

#include <array>

#include "AltTabPlus.Common/Assert.h"

namespace AltTabPlus::Input
{
    namespace
    {
        const std::vector<std::pair<KeyChord, SystemShortcut>>& SystemShortcuts()
        {
            static const auto list = []
            {
                // Alt+Tab, Alt+Shift+Tab and Ctrl+Alt+Tab are deliberately missing: replacing
                // them is the point of the app.
                const std::array<SystemShortcut, 20> shortcuts = {{
                    {"Ctrl+Alt+Delete", "Windows security screen", true},
                    {"Win+L", "Lock the PC", true},
                    {"Win+Tab", "Task View", false},
                    {"Win+D", "Show desktop", false},
                    {"Win+E", "File Explorer", false},
                    {"Win+R", "Run dialog", false},
                    {"Win+I", "Settings", false},
                    {"Win+X", "Quick Link menu", false},
                    {"Win+S", "Search", false},
                    {"Win+V", "Clipboard history", false},
                    {"Win+Space", "Switch keyboard layout", false},
                    {"Win+Period", "Emoji panel", false},
                    {"Win+Shift+S", "Screenshot", false},
                    {"Win+Up", "Maximise window", false},
                    {"Win+Down", "Minimise or restore window", false},
                    {"Win+Left", "Snap window left", false},
                    {"Win+Right", "Snap window right", false},
                    {"Ctrl+Shift+Escape", "Task Manager", false},
                    {"Ctrl+Escape", "Start menu", false},
                    {"Alt+F4", "Close window", false},
                }};
                std::vector<std::pair<KeyChord, SystemShortcut>> parsed;
                for (const auto& shortcut : shortcuts)
                {
                    auto chord = ParseChord(shortcut.chord);
                    ATP_ASSERT_MSG(chord, "bad system shortcut {}", shortcut.chord);
                    if (chord)
                    {
                        parsed.emplace_back(*chord.chord, shortcut);
                    }
                }
                return parsed;
            }();
            return list;
        }

        struct Analysis
        {
            std::vector<KeymapProblem> problems;
            std::vector<bool> keep;
            std::vector<ResolvedBinding> resolved;
        };

        Analysis Analyse(const Keymap& keymap, const CommandRegistry& registry)
        {
            Analysis result;
            result.keep.assign(keymap.bindings.size(), false);
            result.resolved.resize(keymap.bindings.size());

            for (std::size_t i = 0; i < keymap.bindings.size(); ++i)
            {
                const Binding& binding  = keymap.bindings[i];
                const std::string where = "\"" + FormatChord(binding.chord) + "\" → " + binding.command;

                if (!binding.chord.IsValid())
                {
                    result.problems.push_back({KeymapProblem::Kind::InvalidChord, i, std::nullopt,
                                               "Binding " + std::to_string(i + 1) + " has no key"});
                    continue;
                }
                const auto command = registry.Find(binding.command);
                if (!command)
                {
                    result.problems.push_back({KeymapProblem::Kind::UnknownCommand, i, std::nullopt,
                                               where + ": unknown command \"" + binding.command + "\""});
                    continue;
                }
                const CommandInfo& info = registry.Info(*command);

                if (info.scope == CommandScope::Global)
                {
                    if (auto system = FindSystemShortcut(binding.chord))
                    {
                        if (system->reserved)
                        {
                            result.problems.push_back({KeymapProblem::Kind::ReservedBySystem, i, std::nullopt,
                                                       where + ": Windows reserves " + system->chord + " (" +
                                                           system->description + ") and never passes it to apps"});
                            continue;
                        }
                        result.problems.push_back({KeymapProblem::Kind::OverridesSystem, i, std::nullopt,
                                                   where + ": replaces the Windows shortcut " + system->chord + " (" +
                                                       system->description + ")"});
                    }
                }

                bool conflict = false;
                for (std::size_t j = 0; j < i && !conflict; ++j)
                {
                    if (result.keep[j] && result.resolved[j].scope == info.scope &&
                        ChordsOverlap(result.resolved[j].chord, binding.chord))
                    {
                        result.problems.push_back({KeymapProblem::Kind::Conflict, i, j,
                                                   where + ": conflicts with \"" +
                                                       FormatChord(keymap.bindings[j].chord) + "\" → " +
                                                       keymap.bindings[j].command});
                        conflict = true;
                    }
                }
                if (conflict)
                {
                    continue;
                }
                result.keep[i]     = true;
                result.resolved[i] = ResolvedBinding{binding.chord, *command, info.scope, info.flags};
            }
            return result;
        }
    }

    bool Keymap::Add(std::string_view chordText, std::string_view commandId)
    {
        auto parsed = ParseChord(chordText);
        ATP_ASSERT_MSG(parsed, "bad chord \"{}\": {}", chordText, parsed.error);
        if (!parsed)
        {
            return false;
        }
        bindings.push_back(Binding{*parsed.chord, std::string(commandId)});
        return true;
    }

    CompiledKeymap CompiledKeymap::Compile(const Keymap& keymap, const CommandRegistry& registry,
                                           std::vector<KeymapProblem>* problems)
    {
        Analysis analysis = Analyse(keymap, registry);
        CompiledKeymap compiled;
        for (std::size_t i = 0; i < analysis.resolved.size(); ++i)
        {
            if (!analysis.keep[i])
            {
                continue;
            }
            const ResolvedBinding& binding = analysis.resolved[i];
            (binding.scope == CommandScope::Global ? compiled.m_global : compiled.m_whileOpen).push_back(binding);
        }
        if (problems)
        {
            *problems = std::move(analysis.problems);
        }
        return compiled;
    }

    CommandIndex CompiledKeymap::LookupWhileOpen(std::uint8_t vk, const ModifierState& held,
                                                 const ModifierSpec& anchor) const
    {
        for (const auto& binding : m_whileOpen)
        {
            if (binding.chord.key == vk && binding.chord.holdKey == 0 &&
                ModifiersMatchIgnoring(binding.chord.modifiers, held, anchor))
            {
                return binding.command;
            }
        }
        return kNoCommand;
    }

    std::vector<KeyChord> CompiledKeymap::ChordsFor(CommandIndex command) const
    {
        std::vector<KeyChord> chords;
        for (const auto* list : {&m_global, &m_whileOpen})
        {
            for (const auto& binding : *list)
            {
                if (binding.command == command)
                {
                    chords.push_back(binding.chord);
                }
            }
        }
        return chords;
    }

    std::vector<KeymapProblem> ValidateKeymap(const Keymap& keymap, const CommandRegistry& registry)
    {
        return Analyse(keymap, registry).problems;
    }

    std::optional<SystemShortcut> FindSystemShortcut(const KeyChord& chord)
    {
        for (const auto& [systemChord, shortcut] : SystemShortcuts())
        {
            if (ChordsOverlap(systemChord, chord))
            {
                return shortcut;
            }
        }
        return std::nullopt;
    }

    std::vector<CommandIndex> RegisterAppCommands(CommandRegistry& registry, const Keymap& keymap)
    {
        std::vector<CommandIndex> added;
        for (const Binding& binding : keymap.bindings)
        {
            if (const auto monitor = NumberTarget(binding.command, kMoveToMonitorPrefix);
                monitor && !registry.Find(binding.command))
            {
                const auto n             = std::to_string(*monitor);
                const CommandIndex index = registry.Register({binding.command, "Move to monitor " + n,
                                                              "Move the selected window to monitor " + n + ".",
                                                              CommandScope::WhileOpen, CommandFlags::None});
                if (index != kNoCommand)
                    added.push_back(index);
                continue;
            }
            if (const auto desktop = NumberTarget(binding.command, kDesktopGotoPrefix);
                desktop && !registry.Find(binding.command))
            {
                const auto n = std::to_string(*desktop);
                const CommandIndex index =
                    registry.Register({binding.command, "Go to desktop " + n, "Switch to virtual desktop " + n + ".",
                                       CommandScope::Global, CommandFlags::None});
                if (index != kNoCommand)
                    added.push_back(index);
                continue;
            }
            if (const auto profile = ProfileSetTarget(binding.command); profile && !registry.Find(binding.command))
            {
                const bool automatic = *profile == "auto";
                const CommandIndex index =
                    registry.Register({binding.command, automatic ? "Automatic profile" : "Use profile " + *profile,
                                       automatic ? "Let profiles switch on by their conditions again"
                                                 : "Use the profile \"" + *profile + "\" until another is chosen",
                                       CommandScope::Global, CommandFlags::None});
                if (index != kNoCommand)
                    added.push_back(index);
                continue;
            }
            if (PluginRunTarget(binding.command))
            {
                if (!registry.Find(binding.command))
                {
                    const CommandIndex index = RegisterPluginCommand(registry, binding.command, {}, {});
                    if (index != kNoCommand)
                        added.push_back(index);
                }
                continue;
            }
            const auto target = AppFocusTarget(binding.command);
            if (!target || registry.Find(binding.command))
            {
                continue;
            }
            // "C:\…\firefox.exe" → "firefox"; "Microsoft.WindowsTerminal_8wekyb3d8bbwe!App" → the
            // part before '_' or '!'.
            std::string name = *target;
            if (const auto slash = name.find_last_of("\\/"); slash != std::string::npos)
            {
                name = name.substr(slash + 1);
                if (const auto dot = name.find_last_of('.'); dot != std::string::npos && dot > 0)
                    name.resize(dot);
            }
            else if (const auto cut = name.find_first_of("_!"); cut != std::string::npos && cut > 0)
            {
                name.resize(cut);
            }
            const CommandIndex index =
                registry.Register({binding.command, "Switch to " + name,
                                   "Brings up " + name + ", cycles through its windows, or starts it",
                                   CommandScope::Global, CommandFlags::None});
            if (index != kNoCommand)
            {
                added.push_back(index);
            }
        }
        return added;
    }

    void AddWinTab(Keymap& keymap)
    {
        const std::pair<const char*, std::string_view> wanted[] = {{"Win+Tab", CommandIds::Open},
                                                                   {"Win+Shift+Tab", CommandIds::OpenReverse}};
        for (const auto& [text, command] : wanted)
        {
            const auto parsed = ParseChord(text);
            const auto chord  = parsed.chord;
            if (chord && std::none_of(keymap.bindings.begin(), keymap.bindings.end(),
                                      [&](const Binding& b) { return ChordsOverlap(b.chord, *chord); }))
                keymap.bindings.push_back({*chord, std::string(command)});
        }
    }

    Keymap DefaultWindowsKeymap()
    {
        Keymap keymap;
        keymap.name = "Windows";

        // Global: open the switcher
        keymap.Add("Alt+Tab", CommandIds::Open);
        keymap.Add("Alt+Shift+Tab", CommandIds::OpenReverse);
        keymap.Add("Alt+Backtick", CommandIds::OpenCurrentApp);
        keymap.Add("Ctrl+Alt+Tab", CommandIds::OpenSticky);
        keymap.Add("Ctrl+Alt+Space", CommandIds::OpenPalette);

        // While open. Plain letters are left free for search, so
        // window actions use Ctrl+letter.
        keymap.Add("Tab", CommandIds::Next);
        keymap.Add("Shift+Tab", CommandIds::Previous);
        keymap.Add("Backtick", CommandIds::Next);
        keymap.Add("Shift+Backtick", CommandIds::Previous);
        keymap.Add("Enter", CommandIds::Activate);
        keymap.Add("Escape", CommandIds::Cancel);
        keymap.Add("Left", CommandIds::Left);
        keymap.Add("Right", CommandIds::Right);
        keymap.Add("Up", CommandIds::Up);
        keymap.Add("Down", CommandIds::Down);
        keymap.Add("Home", CommandIds::First);
        keymap.Add("End", CommandIds::Last);
        keymap.Add("PageUp", CommandIds::PageUp);
        keymap.Add("PageDown", CommandIds::PageDown);
        for (int n = 1; n <= 9; ++n)
        {
            keymap.Add(std::to_string(n), SelectIndexId(n));
        }
        keymap.Add("Delete", CommandIds::CloseWindow);
        keymap.Add("Ctrl+W", CommandIds::CloseWindow);
        keymap.Add("Ctrl+Q", CommandIds::CloseApp);
        keymap.Add("Ctrl+M", CommandIds::Minimize);
        keymap.Add("Ctrl+X", CommandIds::ToggleMaximize);
        keymap.Add("Ctrl+Shift+Delete", CommandIds::TerminateProcess);
        keymap.Add("Shift+Left", CommandIds::MoveToPrevMonitor);
        keymap.Add("Shift+Right", CommandIds::MoveToNextMonitor);
        keymap.Add("Ctrl+P", CommandIds::TogglePin);
        keymap.Add("Shift+Slash", CommandIds::CheatSheet);
        keymap.Add("Backspace", CommandIds::SearchDeleteChar);
        keymap.Add("Ctrl+Backspace", CommandIds::SearchDeleteWord);
        keymap.Add("Ctrl+F", CommandIds::SearchFocus);
        keymap.Add("Semicolon", CommandIds::ToggleHints);
        keymap.Add("Ctrl+Shift+M", CommandIds::MonitorOnly);
        keymap.Add("Ctrl+Shift+A", CommandIds::FilterApp);
        keymap.Add("Ctrl+Shift+D", CommandIds::FilterDesktop);
        keymap.Add("Ctrl+Shift+T", CommandIds::FilterTabs);
        keymap.Add("Ctrl+Shift+H", CommandIds::FilterClosed);
        keymap.Add("Ctrl+Shift+Backspace", CommandIds::FilterClear);
        keymap.Add("Ctrl+Shift+S", CommandIds::SortCycle);
        keymap.Add("Ctrl+Shift+Left", CommandIds::SnapLeft);
        keymap.Add("Ctrl+Shift+Right", CommandIds::SnapRight);
        keymap.Add("Ctrl+Shift+Up", CommandIds::SnapTop);
        keymap.Add("Ctrl+Shift+Down", CommandIds::SnapBottom);
        keymap.Add("Ctrl+Shift+C", CommandIds::Centre);
        keymap.Add("Ctrl+Shift+Z", CommandIds::RestorePlacement);
        keymap.Add("Ctrl+1", CommandIds::SnapLeftThird);
        keymap.Add("Ctrl+2", CommandIds::SnapCentreThird);
        keymap.Add("Ctrl+3", CommandIds::SnapRightThird);
        keymap.Add("Ctrl+4", CommandIds::SnapLeftTwoThirds);
        keymap.Add("Ctrl+5", CommandIds::SnapRightTwoThirds);
        keymap.Add("Ctrl+Space", CommandIds::Mark);
        keymap.Add("Ctrl+A", CommandIds::MarkAll);
        keymap.Add("Ctrl+E", CommandIds::Tile);
        keymap.Add("Ctrl+G", CommandIds::SetToggle);
        keymap.Add("Ctrl+U", CommandIds::ToggleMute);
        keymap.Add("Ctrl+Shift+Space", CommandIds::Peek);
        keymap.Add("Ctrl+T", CommandIds::ToggleTopmost);
        keymap.Add("Ctrl+C", CommandIds::CopyTitle);
        keymap.Add("Ctrl+N", CommandIds::NewWindow);
        keymap.Add("Ctrl+O", CommandIds::OpenLocation);
        keymap.Add("Ctrl+Right", CommandIds::GroupExpand);
        keymap.Add("Ctrl+Left", CommandIds::GroupCollapse);
        return keymap;
    }
}
