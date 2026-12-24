#include "Commands.h"

#include <algorithm>

#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Common/Log.h"

namespace AltTabPlus::Input
{
    CommandRegistry::CommandRegistry(const CommandRegistry& other)
    {
        std::shared_lock lock(other.m_lock);
        m_commands = other.m_commands;
    }

    CommandRegistry& CommandRegistry::operator=(const CommandRegistry& other)
    {
        if (this != &other)
        {
            std::scoped_lock lock(m_lock, other.m_lock);
            m_commands = other.m_commands;
        }
        return *this;
    }

    CommandIndex CommandRegistry::Register(CommandInfo info)
    {
        if (!ATP_VERIFY(!info.id.empty()))
        {
            return kNoCommand;
        }
        std::unique_lock lock(m_lock);
        if (FindLocked(info.id))
        {
            ATP_ASSERT_MSG(false, "command \"{}\" registered twice", info.id);
            return kNoCommand;
        }
        if (!ATP_VERIFY(m_commands.size() < kNoCommand))
        {
            return kNoCommand;
        }
        m_commands.push_back(Entry{std::move(info), nullptr});
        return static_cast<CommandIndex>(m_commands.size() - 1);
    }

    std::size_t CommandRegistry::Count() const
    {
        std::shared_lock lock(m_lock);
        return m_commands.size();
    }

    std::optional<CommandIndex> CommandRegistry::Find(std::string_view id) const
    {
        std::shared_lock lock(m_lock);
        return FindLocked(id);
    }

    std::optional<CommandIndex> CommandRegistry::FindLocked(std::string_view id) const
    {
        for (std::size_t i = 0; i < m_commands.size(); ++i)
        {
            if (m_commands[i].info.id == id)
            {
                return static_cast<CommandIndex>(i);
            }
        }
        return std::nullopt;
    }

    const CommandInfo& CommandRegistry::Info(CommandIndex index) const
    {
        std::shared_lock lock(m_lock);
        ATP_ASSERT(index < m_commands.size());
        return m_commands.at(index).info;
    }

    bool CommandRegistry::HasFlag(CommandIndex index, std::uint32_t flag) const
    {
        std::shared_lock lock(m_lock);
        return index < m_commands.size() && (m_commands[index].info.flags & flag) == flag;
    }

    void CommandRegistry::SetHandler(CommandIndex index, CommandHandler handler)
    {
        std::unique_lock lock(m_lock);
        if (ATP_VERIFY(index < m_commands.size()))
        {
            m_commands[index].handler = std::move(handler);
        }
    }

    bool CommandRegistry::HasHandler(CommandIndex index) const
    {
        std::shared_lock lock(m_lock);
        return index < m_commands.size() && m_commands[index].handler != nullptr;
    }

    bool CommandRegistry::Execute(const CommandContext& context) const
    {
        const Entry* found = nullptr;
        {
            std::shared_lock lock(m_lock);
            if (context.command >= m_commands.size())
            {
                return false;
            }
            found = &m_commands[context.command];
        }
        // Handlers run without the lock: they may look commands up, and only the engine thread
        // (which this is) changes handlers.
        const Entry& entry = *found;
        if (!entry.handler)
        {
            ATP_LOG_DEBUG("Command {} has no handler yet", entry.info.id);
            return false;
        }
        entry.handler(context);
        return true;
    }

    std::optional<std::string> AppFocusTarget(std::string_view commandId)
    {
        if (!commandId.starts_with(kAppFocusPrefix) || commandId.size() == kAppFocusPrefix.size())
        {
            return std::nullopt;
        }
        return std::string(commandId.substr(kAppFocusPrefix.size()));
    }

    std::optional<std::string> ProfileSetTarget(std::string_view commandId)
    {
        if (!commandId.starts_with(kProfileSetPrefix) || commandId.size() == kProfileSetPrefix.size())
            return std::nullopt;
        return std::string(commandId.substr(kProfileSetPrefix.size()));
    }

    std::optional<std::string> PresetTarget(std::string_view commandId)
    {
        if (!commandId.starts_with(kSwitcherOpenPrefix) || commandId.size() == kSwitcherOpenPrefix.size())
            return std::nullopt;
        return std::string(commandId.substr(kSwitcherOpenPrefix.size()));
    }

    std::string PresetCommandId(std::string_view preset)
    {
        return std::string(kSwitcherOpenPrefix) + std::string(preset);
    }

    CommandIndex RegisterPresetCommand(CommandRegistry& registry, const std::string& preset,
                                       const std::string& displayName)
    {
        if (preset.empty())
            return kNoCommand;
        const std::string id = PresetCommandId(preset);
        if (const auto existing = registry.Find(id))
            return *existing;
        const std::string name = displayName.empty() ? preset : displayName;
        return registry.Register({id, "Open " + name, "Open the switcher preset \"" + name + "\".",
                                  CommandScope::Global, CommandFlags::OpensSwitcher});
    }

    std::optional<std::string> WorkspaceTarget(std::string_view commandId)
    {
        if (!commandId.starts_with(kWorkspaceRestorePrefix) || commandId.size() == kWorkspaceRestorePrefix.size())
            return std::nullopt;
        return std::string(commandId.substr(kWorkspaceRestorePrefix.size()));
    }

    std::string WorkspaceCommandId(std::string_view workspace)
    {
        return std::string(kWorkspaceRestorePrefix) + std::string(workspace);
    }

    CommandIndex RegisterWorkspaceCommand(CommandRegistry& registry, const std::string& workspace,
                                          const std::string& displayName)
    {
        if (workspace.empty())
            return kNoCommand;
        const std::string id = WorkspaceCommandId(workspace);
        if (const auto existing = registry.Find(id))
            return *existing;
        const std::string name = displayName.empty() ? workspace : displayName;
        return registry.Register({id, "Restore " + name,
                                  "Put the windows of the workspace \"" + name +
                                      "\" back where they were, starting the apps that aren't open.",
                                  CommandScope::Global, CommandFlags::None});
    }

    std::optional<std::string> PluginRunTarget(std::string_view commandId)
    {
        if (!commandId.starts_with(kPluginRunPrefix))
            return std::nullopt;
        const std::string_view target = commandId.substr(kPluginRunPrefix.size());
        const auto dot                = target.find('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 == target.size())
            return std::nullopt;
        return std::string(target);
    }

    CommandIndex RegisterPluginCommand(CommandRegistry& registry, const std::string& commandId,
                                       const std::string& displayName, const std::string& description)
    {
        const auto target = PluginRunTarget(commandId);
        if (!target)
            return kNoCommand;
        if (const auto existing = registry.Find(commandId))
            return *existing;
        return registry.Register({commandId, displayName.empty() ? "Plugin action " + *target : displayName,
                                  description.empty() ? "Ask the plugin to run \"" + *target + "\"." : description,
                                  CommandScope::Global, CommandFlags::None});
    }

    std::optional<std::string> PlaceTarget(std::string_view commandId)
    {
        if (!commandId.starts_with(kPlacePrefix) || commandId.size() == kPlacePrefix.size())
            return std::nullopt;
        return std::string(commandId.substr(kPlacePrefix.size()));
    }

    CommandIndex RegisterPlaceCommand(CommandRegistry& registry, const std::string& position)
    {
        if (position.empty())
            return kNoCommand;
        const std::string id = std::string(kPlacePrefix) + position;
        if (const auto existing = registry.Find(id))
            return *existing;
        return registry.Register({id, "Position: " + position,
                                  "Put the selected window at your position \"" + position + "\".",
                                  CommandScope::WhileOpen, CommandFlags::None});
    }

    std::optional<int> NumberTarget(std::string_view commandId, std::string_view prefix)
    {
        if (!commandId.starts_with(prefix))
            return std::nullopt;
        const std::string_view digits = commandId.substr(prefix.size());
        if (digits.empty() || digits.size() > 2 || digits.front() == '0' ||
            !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return std::nullopt;
        return std::stoi(std::string(digits));
    }

    std::string AppFocusId(std::string_view target)
    {
        return std::string(kAppFocusPrefix) + std::string(target);
    }

    std::string SelectIndexId(int n)
    {
        return "switcher.select" + std::to_string(n);
    }

    void RegisterBuiltInCommands(CommandRegistry& registry)
    {
        using namespace CommandFlags;
        const auto global = [&](std::string_view id, const char* name, const char* description, std::uint32_t flags)
        { registry.Register({std::string(id), name, description, CommandScope::Global, flags}); };
        const auto whileOpen = [&](std::string_view id, const char* name, const char* description)
        { registry.Register({std::string(id), name, description, CommandScope::WhileOpen, None}); };

        global(CommandIds::Open, "Open switcher", "Show the switcher and select the previous window.", OpensSwitcher);
        global(CommandIds::OpenReverse, "Open switcher (reverse)", "Show the switcher and select the last window.",
               OpensSwitcher);
        global(CommandIds::OpenCurrentApp, "Switch within app", "Show only the current app's windows.", OpensSwitcher);
        global(CommandIds::OpenSticky, "Open switcher (sticky)",
               "Show the switcher and keep it open after the keys are released.", OpensSwitcher | Sticky);
        global(CommandIds::ProfileNext, "Next profile",
               "Use the next profile (automatic choice, then each profile in turn).", None);
        global(CommandIds::OpenPalette, "Command palette",
               "Search for something to do: act on the current window, open an app or go to another desktop.",
               OpensSwitcher | Sticky);
        global(CommandIds::HistoryShow, "Recently closed windows",
               "Show the windows closed recently; choosing one starts its app again.", OpensSwitcher | Sticky);
        global(CommandIds::FastSearch, "Fast search",
               "Open the switcher ready for typing. With the fast search key held, letting go switches.",
               OpensSwitcher | Sticky);
        global(CommandIds::ShowDesktop, "Show desktop",
               "Minimise everything to show the desktop, or bring the windows back.", None);
        global(CommandIds::TogglePause, "Pause or resume", "Hand Alt+Tab back to Windows, or take it over again.",
               None);
        global(CommandIds::WorkspaceSave, "Save windows as a workspace",
               "Save where the open windows are, to put them back later (Settings > Profiles).", None);

        whileOpen(CommandIds::Next, "Next window", "Move the selection forward.");
        whileOpen(CommandIds::Previous, "Previous window", "Move the selection backward.");
        whileOpen(CommandIds::Activate, "Switch to selection", "Switch to the selected window and close the switcher.");
        whileOpen(CommandIds::Cancel, "Cancel", "Close the switcher and stay on the current window.");
        whileOpen(CommandIds::Left, "Move left", "Move the selection left.");
        whileOpen(CommandIds::Right, "Move right", "Move the selection right.");
        whileOpen(CommandIds::Up, "Move up", "Move the selection up.");
        whileOpen(CommandIds::Down, "Move down", "Move the selection down.");
        whileOpen(CommandIds::First, "First window", "Select the first window.");
        whileOpen(CommandIds::Last, "Last window", "Select the last window.");
        whileOpen(CommandIds::PageUp, "Page up", "Move the selection up a page.");
        whileOpen(CommandIds::PageDown, "Page down", "Move the selection down a page.");
        for (int n = 1; n <= 9; ++n)
        {
            registry.Register({SelectIndexId(n), "Select window " + std::to_string(n),
                               "Select window number " + std::to_string(n) + ".", CommandScope::WhileOpen, None});
        }
        whileOpen(CommandIds::CloseWindow, "Close window", "Close the selected window.");
        whileOpen(CommandIds::CloseApp, "Close app", "Close every window of the selected app.");
        whileOpen(CommandIds::Minimize, "Minimise window", "Minimise the selected window.");
        whileOpen(CommandIds::ToggleMaximize, "Maximise or restore", "Maximise or restore the selected window.");
        whileOpen(CommandIds::TerminateProcess, "End process", "End the selected window's process (asks first).");
        whileOpen(CommandIds::MoveToPrevMonitor, "Move to previous monitor",
                  "Move the selected window to the previous monitor.");
        whileOpen(CommandIds::MoveToNextMonitor, "Move to next monitor",
                  "Move the selected window to the next monitor.");
        whileOpen(CommandIds::TogglePin, "Pin or unpin", "Pin the selected window to the front of the list.");
        whileOpen(CommandIds::SnapLeft, "Left half", "Put the selected window on the left half of its monitor.");
        whileOpen(CommandIds::SnapRight, "Right half", "Put the selected window on the right half of its monitor.");
        whileOpen(CommandIds::SnapTop, "Top half", "Put the selected window on the top half of its monitor.");
        whileOpen(CommandIds::SnapBottom, "Bottom half", "Put the selected window on the bottom half of its monitor.");
        whileOpen(CommandIds::SnapTopLeft, "Top-left quarter", "Put the selected window in the top-left quarter.");
        whileOpen(CommandIds::SnapTopRight, "Top-right quarter", "Put the selected window in the top-right quarter.");
        whileOpen(CommandIds::SnapBottomLeft, "Bottom-left quarter",
                  "Put the selected window in the bottom-left quarter.");
        whileOpen(CommandIds::SnapBottomRight, "Bottom-right quarter",
                  "Put the selected window in the bottom-right quarter.");
        whileOpen(CommandIds::SnapLeftThird, "Left third", "Put the selected window on the left third of its monitor.");
        whileOpen(CommandIds::SnapCentreThird, "Centre third",
                  "Put the selected window on the middle third of its monitor.");
        whileOpen(CommandIds::SnapRightThird, "Right third",
                  "Put the selected window on the right third of its monitor.");
        whileOpen(CommandIds::SnapLeftTwoThirds, "Left two thirds",
                  "Put the selected window on the left two thirds of its monitor.");
        whileOpen(CommandIds::SnapRightTwoThirds, "Right two thirds",
                  "Put the selected window on the right two thirds of its monitor.");
        whileOpen(CommandIds::Mark, "Select or deselect",
                  "Add the window to the ones you're selecting, or take it out. Close, minimise, move and the other "
                  "window actions then apply to all of them.");
        whileOpen(CommandIds::MarkAll, "Select all", "Select every window in the list, or none.");
        whileOpen(CommandIds::Tile, "Arrange side by side",
                  "Arrange the windows you selected side by side on one monitor.");
        whileOpen(CommandIds::SetToggle, "Make or undo a window set",
                  "Keep the windows you selected together: switching to one brings the others forward too. On a "
                  "window that's in a set, undo it.");
        whileOpen(CommandIds::Centre, "Centre", "Centre the selected window on its monitor.");
        whileOpen(CommandIds::RestorePlacement, "Restore position",
                  "Put the selected window back where it was before it was snapped, centred or moved.");
        whileOpen(CommandIds::ToggleMute, "Mute or unmute",
                  "Mute the selected window's app, or let it be heard again.");
        whileOpen(CommandIds::Peek, "Peek at the window",
                  "Show the selected window full size, where it is on the desktop, or stop.");
        whileOpen(CommandIds::ToggleTopmost, "Always on top", "Keep the selected window above others, or stop.");
        whileOpen(CommandIds::CopyTitle, "Copy title", "Copy the selected window's title.");
        whileOpen(CommandIds::MinimizeOthers, "Minimise others", "Minimise every other window in the list.");
        whileOpen(CommandIds::NewWindow, "New window", "Start another copy of the selected window's app.");
        whileOpen(CommandIds::OpenLocation, "Open file location",
                  "Show the selected window's program in File Explorer.");
        whileOpen(CommandIds::CloseOthers, "Close other windows of the app",
                  "Close the selected app's other windows, keeping this one.");
        whileOpen(CommandIds::CheatSheet, "Show shortcuts", "Show every shortcut available in the switcher.");
        whileOpen(CommandIds::SearchDeleteChar, "Delete character", "Delete the last character of the search.");
        whileOpen(CommandIds::SearchDeleteWord, "Delete word", "Delete the last word of the search.");
        whileOpen(CommandIds::ToggleHints, "Show or hide hint keys",
                  "Show a letter label on each window; typing a label switches to it.");
        whileOpen(CommandIds::Select, "Select window", "Select the window under the pointer.");
        whileOpen(CommandIds::AutoArrange, "Auto-arrange canvas",
                  "Forget the canvas positions you arranged and lay windows out automatically.");
        whileOpen(CommandIds::MonitorOnly, "This monitor only",
                  "Show only the windows on the switcher's monitor, or every window again.");
        whileOpen(CommandIds::FilterApp, "Only this app", "Show only the selected window's app (the app: filter).");
        whileOpen(CommandIds::FilterDesktop, "Only this desktop",
                  "Show only the windows on the current virtual desktop (the # filter).");
        whileOpen(CommandIds::FilterTabs, "Only tabs", "Show only tabs, or everything again (the tab: filter).");
        whileOpen(CommandIds::FilterClosed, "Recently closed",
                  "Show the windows closed recently; choosing one starts its app again (the closed: filter).");
        whileOpen(CommandIds::FilterClear, "Remove filters", "Remove every filter from the search, keeping the text.");
        whileOpen(CommandIds::SortCycle, "Change sort order",
                  "Sort by recent use, app, monitor, desktop or title, in turn.");
        whileOpen(CommandIds::GroupExpand, "Show windows or tabs",
                  "Show the selected app's windows (one entry per app) or the window's tabs (grouped by window) in "
                  "place.");
        whileOpen(CommandIds::GroupCollapse, "Hide windows or tabs",
                  "Fold the app's windows or the window's tabs away again.");
        whileOpen(CommandIds::SearchClear, "Clear search", "Clear the search and show every window again.");
        whileOpen(CommandIds::SearchFocus, "Type in the search box",
                  "Keep the switcher open and type into a real text box (for IME input such as Chinese or "
                  "Japanese).");
    }
}
