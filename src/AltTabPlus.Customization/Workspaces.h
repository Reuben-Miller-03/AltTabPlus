#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    // One window of a workspace: which app, and where its frame was.
    struct WorkspaceWindow
    {
        std::string app;       // exe path or AppUserModelID (UTF-8): what restoring starts if it's missing
        std::string title;     // when saved, to pair windows of the same app with the right place
        int x             = 0; // visible frame in physical pixels, virtual-screen coordinates (the
        int y             = 0; // restored size for maximised and minimised windows)
        int width         = 0;
        int height        = 0;
        std::string state = "normal"; // "normal", "maximized", "minimized"
        // A browser window saved with its tabs (tabs.saveAddresses): the browser's exe and the web
        // addresses, reopened when the window isn't there any more. Empty otherwise.
        std::string browser;
        std::vector<std::string> tabs;
        bool operator==(const WorkspaceWindow&) const = default;
    };

    // A named set of windows, saved from the screen and put back by "workspace.restore:<name>".
    struct Workspace
    {
        std::string name;        // used in the command id; letters, digits, '-', '_', '.'
        std::string displayName; // shown in Settings, the tray and the palette
        std::vector<WorkspaceWindow> windows;
        bool operator==(const Workspace&) const = default;
    };

    struct WorkspacesDocument
    {
        std::vector<Workspace> workspaces;
        const Workspace* Find(std::string_view name) const;
        // "workspace-N" for the lowest N not taken.
        std::string UnusedName() const;
    };

    // workspaces.json in the settings folder. Bad windows and workspaces are reported and skipped,
    // as are duplicate names after the first.
    WorkspacesDocument ParseWorkspaces(const Settings::Json& json,
                                       std::vector<Settings::ValidationIssue>* issues = nullptr);
    Settings::Json WorkspacesToJson(const WorkspacesDocument& document);
    Settings::Json WorkspacesJsonSchema();
}
