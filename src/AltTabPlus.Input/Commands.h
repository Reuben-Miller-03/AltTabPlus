#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <shared_mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "KeyChord.h"

namespace AltTabPlus::Input
{
    // Where a command's key bindings are active.
    enum class CommandScope : std::uint8_t
    {
        Global,    // any time; the keyboard hook swallows the chord
        WhileOpen, // only while the switcher is showing
    };

    namespace CommandFlags
    {
        inline constexpr std::uint32_t None          = 0;
        inline constexpr std::uint32_t OpensSwitcher = 1u << 0; // hook marks the switcher open when triggered
        inline constexpr std::uint32_t Sticky        = 1u << 1; // switcher stays open after modifiers are released
    }

    using CommandIndex                       = std::uint16_t;
    inline constexpr CommandIndex kNoCommand = 0xFFFF;

    struct CommandInfo
    {
        std::string id;          // stable, used in keymap files: "window.close"
        std::string displayName; // shown in settings: "Close window"
        std::string description;
        CommandScope scope  = CommandScope::WhileOpen;
        std::uint32_t flags = CommandFlags::None;
    };

    struct CommandContext
    {
        CommandIndex command = kNoCommand;
        KeyChord chord;      // the chord that triggered it, if any
        bool repeat = false; // key auto-repeat
        // The switcher entry a mouse action is aimed at (e.g. the card clicked), -1 for the
        // selection. Keyboard commands always use -1.
        int target = -1;
    };

    using CommandHandler = std::function<void(const CommandContext&)>;

    // Every user-facing action is a registered command; key handlers never call actions
    // directly. The built-ins are registered at startup; the engine adds direct app shortcuts
    // ("app.focus:…") when a keymap is loaded. Lookups (Find, Info, HasFlag, Count) are safe from
    // any thread and Info's references stay valid; Register, SetHandler and Execute run on the
    // engine thread.
    class CommandRegistry
    {
    public:
        CommandRegistry() = default;
        CommandRegistry(const CommandRegistry& other);
        CommandRegistry& operator=(const CommandRegistry& other);

        // Returns the new command's index, or kNoCommand if the id is empty or already taken.
        CommandIndex Register(CommandInfo info);

        std::optional<CommandIndex> Find(std::string_view id) const;
        const CommandInfo& Info(CommandIndex index) const;
        bool HasFlag(CommandIndex index, std::uint32_t flag) const;
        std::size_t Count() const;

        void SetHandler(CommandIndex index, CommandHandler handler); // null: the command does nothing
        bool HasHandler(CommandIndex index) const;

        // Runs the command's handler. Returns false if it has no handler.
        bool Execute(const CommandContext& context) const;

    private:
        struct Entry
        {
            CommandInfo info;
            CommandHandler handler;
        };
        std::optional<CommandIndex> FindLocked(std::string_view id) const;

        mutable std::shared_mutex m_lock;
        std::deque<Entry> m_commands; // a deque, so Info's references survive later Registers
    };

    // Direct app shortcuts: "app.focus:<app>" brings the app's most
    // recent window to the front, cycles through its windows when pressed again, and starts the
    // app when it isn't running. <app> is an AppUserModelID or an exe path (Engine::AppKey).
    inline constexpr std::string_view kAppFocusPrefix = "app.focus:";
    std::optional<std::string> AppFocusTarget(std::string_view commandId); // nullopt if not app.focus
    std::string AppFocusId(std::string_view target);

    // Profiles: "profile.set:<name>" uses that profile ("" after the colon
    // is not allowed; "profile.set:auto" goes back to automatic choice); "profile.next" steps through them.
    inline constexpr std::string_view kProfileSetPrefix = "profile.set:";
    std::optional<std::string> ProfileSetTarget(std::string_view commandId); // nullopt if not profile.set

    // Switcher presets: "switcher.open:<preset>" opens a preset from
    // presets.json. Registered for each preset (RegisterPresetCommand), not from the keymap.
    inline constexpr std::string_view kSwitcherOpenPrefix = "switcher.open:";
    std::optional<std::string> PresetTarget(std::string_view commandId); // nullopt if not switcher.open:
    std::string PresetCommandId(std::string_view preset);
    // Registers (or finds) the preset's command. kNoCommand if the name is empty.
    CommandIndex RegisterPresetCommand(CommandRegistry& registry, const std::string& preset,
                                       const std::string& displayName);

    // Workspaces: "workspace.restore:<name>" puts back a workspace from
    // workspaces.json. Registered for each workspace (RegisterWorkspaceCommand), not from the keymap.
    inline constexpr std::string_view kWorkspaceRestorePrefix = "workspace.restore:";
    std::optional<std::string> WorkspaceTarget(std::string_view commandId); // nullopt if not workspace.restore:
    std::string WorkspaceCommandId(std::string_view workspace);
    CommandIndex RegisterWorkspaceCommand(CommandRegistry& registry, const std::string& workspace,
                                          const std::string& displayName);

    // Plugin actions: "plugin.run:<plugin>.<action>" asks a connected
    // plugin to run one of its actions. Registered when the plugin registers the action, or from
    // the keymap (so a binding works as soon as the plugin connects). Global.
    inline constexpr std::string_view kPluginRunPrefix = "plugin.run:";
    // "<plugin>.<action>", or nullopt if not plugin.run: or either part is empty.
    std::optional<std::string> PluginRunTarget(std::string_view commandId);
    // Registers (or finds) the command. kNoCommand if `commandId` isn't a plugin.run: id.
    CommandIndex RegisterPluginCommand(CommandRegistry& registry, const std::string& commandId,
                                       const std::string& displayName, const std::string& description);

    // Window positions of the user's own (setting windows.positions): "window.place:<name>" puts
    // the selected window there (while open). Registered for each position.
    inline constexpr std::string_view kPlacePrefix = "window.place:";
    std::optional<std::string> PlaceTarget(std::string_view commandId); // nullopt if not window.place:
    CommandIndex RegisterPlaceCommand(CommandRegistry& registry, const std::string& position);

    // Numbered targets: "window.moveToMonitor:2" moves the selected window
    // to monitor 2 (while open); "desktop.goto:3" goes to virtual desktop 3 (anywhere).
    inline constexpr std::string_view kMoveToMonitorPrefix = "window.moveToMonitor:";
    inline constexpr std::string_view kDesktopGotoPrefix   = "desktop.goto:";
    // The number after `prefix` (1…99), or nullopt when `commandId` isn't that command.
    std::optional<int> NumberTarget(std::string_view commandId, std::string_view prefix);

    // Ids of the built-in commands.
    namespace CommandIds
    {
        // Global: open the switcher
        inline constexpr std::string_view Open           = "switcher.open";
        inline constexpr std::string_view OpenReverse    = "switcher.openReverse";
        inline constexpr std::string_view OpenCurrentApp = "switcher.openCurrentApp";
        inline constexpr std::string_view OpenSticky     = "switcher.openSticky";
        inline constexpr std::string_view TogglePause    = "input.togglePause";
        inline constexpr std::string_view ProfileNext    = "profile.next";
        inline constexpr std::string_view OpenPalette    = "palette.open";
        inline constexpr std::string_view HistoryShow    = "history.show";
        inline constexpr std::string_view FastSearch     = "switcher.fastSearch";
        inline constexpr std::string_view ShowDesktop    = "desktop.show";
        inline constexpr std::string_view WorkspaceSave  = "workspace.save";

        // While open: selection and navigation
        inline constexpr std::string_view Next     = "switcher.next";
        inline constexpr std::string_view Previous = "switcher.previous";
        inline constexpr std::string_view Activate = "switcher.activate";
        inline constexpr std::string_view Cancel   = "switcher.cancel";
        inline constexpr std::string_view Left     = "nav.left";
        inline constexpr std::string_view Right    = "nav.right";
        inline constexpr std::string_view Up       = "nav.up";
        inline constexpr std::string_view Down     = "nav.down";
        inline constexpr std::string_view First    = "nav.first";
        inline constexpr std::string_view Last     = "nav.last";
        inline constexpr std::string_view PageUp   = "nav.pageUp";
        inline constexpr std::string_view PageDown = "nav.pageDown";
        // switcher.select1 … switcher.select9: see SelectIndexId()

        // While open: window actions
        inline constexpr std::string_view CloseWindow       = "window.close";
        inline constexpr std::string_view CloseApp          = "app.closeAll";
        inline constexpr std::string_view Minimize          = "window.minimize";
        inline constexpr std::string_view ToggleMaximize    = "window.toggleMaximize";
        inline constexpr std::string_view TerminateProcess  = "process.terminate";
        inline constexpr std::string_view MoveToPrevMonitor = "window.moveToMonitor.previous";
        inline constexpr std::string_view MoveToNextMonitor = "window.moveToMonitor.next";
        inline constexpr std::string_view TogglePin         = "window.togglePin";
        inline constexpr std::string_view CheatSheet        = "help.cheatSheet";
        // While open: placement and more window actions
        inline constexpr std::string_view SnapLeft           = "window.snap.left";
        inline constexpr std::string_view SnapRight          = "window.snap.right";
        inline constexpr std::string_view SnapTop            = "window.snap.top";
        inline constexpr std::string_view SnapBottom         = "window.snap.bottom";
        inline constexpr std::string_view SnapTopLeft        = "window.snap.topLeft";
        inline constexpr std::string_view SnapTopRight       = "window.snap.topRight";
        inline constexpr std::string_view SnapBottomLeft     = "window.snap.bottomLeft";
        inline constexpr std::string_view SnapBottomRight    = "window.snap.bottomRight";
        inline constexpr std::string_view SnapLeftThird      = "window.snap.leftThird";
        inline constexpr std::string_view SnapCentreThird    = "window.snap.centreThird";
        inline constexpr std::string_view SnapRightThird     = "window.snap.rightThird";
        inline constexpr std::string_view SnapLeftTwoThirds  = "window.snap.leftTwoThirds";
        inline constexpr std::string_view SnapRightTwoThirds = "window.snap.rightTwoThirds";
        inline constexpr std::string_view Mark               = "window.mark";
        inline constexpr std::string_view MarkAll            = "window.markAll";
        inline constexpr std::string_view Tile               = "window.tile";
        inline constexpr std::string_view SetToggle          = "set.toggle";
        inline constexpr std::string_view Centre             = "window.center";
        inline constexpr std::string_view RestorePlacement   = "window.restorePlacement";
        inline constexpr std::string_view ToggleMute         = "window.toggleMute";
        inline constexpr std::string_view Peek               = "window.peek";
        inline constexpr std::string_view ToggleTopmost      = "window.toggleTopmost";
        inline constexpr std::string_view CopyTitle          = "window.copyTitle";
        inline constexpr std::string_view MinimizeOthers     = "window.minimizeOthers";
        inline constexpr std::string_view NewWindow          = "app.newWindow";
        inline constexpr std::string_view OpenLocation       = "app.openLocation";
        inline constexpr std::string_view CloseOthers        = "app.closeOthers";

        // While open: search (typing letters adds to the search by itself)
        inline constexpr std::string_view SearchDeleteChar = "search.deleteChar";
        inline constexpr std::string_view SearchDeleteWord = "search.deleteWord";
        inline constexpr std::string_view SearchClear      = "search.clear";
        inline constexpr std::string_view SearchFocus      = "search.focus";

        // While open: other ways to pick
        inline constexpr std::string_view ToggleHints = "hints.toggle";
        inline constexpr std::string_view Select      = "switcher.select"; // mouse: select the targeted entry
        inline constexpr std::string_view AutoArrange = "canvas.autoArrange";
        inline constexpr std::string_view MonitorOnly = "filter.currentMonitor";
        // While open: search filters and sorting
        inline constexpr std::string_view FilterApp     = "filter.app.current";
        inline constexpr std::string_view FilterDesktop = "filter.desktop.current";
        inline constexpr std::string_view FilterTabs    = "filter.tabs";
        inline constexpr std::string_view FilterClosed  = "filter.closed";
        inline constexpr std::string_view FilterClear   = "filter.clear";
        inline constexpr std::string_view SortCycle     = "sort.cycle";
        // While open: tabs (the grouped tab mode)
        inline constexpr std::string_view GroupExpand   = "group.expand";
        inline constexpr std::string_view GroupCollapse = "group.collapse";
    }

    // "switcher.select1" … "switcher.select9" (n = 1…9).
    std::string SelectIndexId(int n);

    // Registers every built-in command.
    void RegisterBuiltInCommands(CommandRegistry& registry);
}
