#include "Palette.h"

#include <algorithm>
#include <memory>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "OverlayModel.h"
#include "StateSnapshot.h"

namespace AltTabPlus::Engine
{
    using Common::Localization::Tr;

    const std::vector<std::string_view>& PaletteWindowCommands()
    {
        static const std::vector<std::string_view> commands = {
            Input::CommandIds::CloseWindow,
            Input::CommandIds::Minimize,
            Input::CommandIds::ToggleMaximize,
            Input::CommandIds::MoveToNextMonitor,
            Input::CommandIds::MoveToPrevMonitor,
            Input::CommandIds::TogglePin,
            Input::CommandIds::SnapLeft,
            Input::CommandIds::SnapRight,
            Input::CommandIds::SnapTop,
            Input::CommandIds::SnapBottom,
            Input::CommandIds::SnapTopLeft,
            Input::CommandIds::SnapTopRight,
            Input::CommandIds::SnapBottomLeft,
            Input::CommandIds::SnapBottomRight,
            Input::CommandIds::SnapLeftThird,
            Input::CommandIds::SnapCentreThird,
            Input::CommandIds::SnapRightThird,
            Input::CommandIds::SnapLeftTwoThirds,
            Input::CommandIds::SnapRightTwoThirds,
            Input::CommandIds::Centre,
            Input::CommandIds::RestorePlacement,
            Input::CommandIds::ToggleTopmost,
            Input::CommandIds::ToggleMute,
            Input::CommandIds::CopyTitle,
            Input::CommandIds::NewWindow,
            Input::CommandIds::OpenLocation,
            Input::CommandIds::MinimizeOthers,
            Input::CommandIds::CloseOthers,
            Input::CommandIds::CloseApp,
            Input::CommandIds::TerminateProcess,
        };
        return commands;
    }

    namespace
    {
        std::wstring CommandName(const Input::CommandRegistry& registry, std::string_view id)
        {
            const auto index = registry.Find(id);
            if (!index)
                return {};
            const auto& info = registry.Info(*index);
            return Tr("command." + info.id + ".name", Common::ToUtf16(info.displayName));
        }

        SwitcherEntry Entry(PaletteItem item, std::wstring title, std::wstring kind)
        {
            SwitcherEntry entry;
            entry.kind         = item.kind == PaletteKind::Command  ? EntryKind::Command
                                 : item.kind == PaletteKind::Launch ? EntryKind::App
                                                                    : EntryKind::Desktop;
            entry.window.title = std::move(title);
            entry.displayName  = std::move(kind);
            entry.palette      = std::make_shared<const PaletteItem>(std::move(item));
            return entry;
        }
    }

    std::vector<SwitcherEntry> BuildPaletteEntries(const PaletteInput& input)
    {
        std::vector<SwitcherEntry> entries;
        if (input.commands && input.target)
        {
            const auto& target     = *input.target;
            const std::wstring app = AppDisplayName(target);
            std::vector<std::string> ids(PaletteWindowCommands().begin(), PaletteWindowCommands().end());
            for (std::size_t i = 0; i < input.commands->Count(); ++i)
            {
                const auto& id = input.commands->Info(static_cast<Input::CommandIndex>(i)).id;
                if (Input::PlaceTarget(id) && (*input.commands).HasHandler(static_cast<Input::CommandIndex>(i)))
                    ids.push_back(id);
            }
            for (const auto& id : ids)
            {
                std::wstring name = CommandName(*input.commands, id);
                if (name.empty())
                    continue;
                PaletteItem item;
                item.kind    = PaletteKind::Command;
                item.command = std::string(id);
                item.window  = target.hwnd;
                // The window's own details (not its handle: entries aren't windows), so the card
                // shows its icon and "close app" finds its app.
                SwitcherEntry entry =
                    Entry(std::move(item), std::move(name), target.title.empty() ? app : target.title);
                entry.window.exePath        = target.exePath;
                entry.window.appUserModelId = target.appUserModelId;
                entry.window.processName    = target.processName;
                entry.window.processId      = target.processId;
                entries.push_back(std::move(entry));
            }
        }
        if (input.commands)
        {
            if (const auto name = CommandName(*input.commands, Input::CommandIds::TogglePause); !name.empty())
            {
                PaletteItem item;
                item.kind    = PaletteKind::Command;
                item.command = std::string(Input::CommandIds::TogglePause);
                entries.push_back(Entry(std::move(item), name, L"AltTabPlus"));
            }
            if (const auto name = CommandName(*input.commands, Input::CommandIds::ShowDesktop); !name.empty())
            {
                PaletteItem item;
                item.kind    = PaletteKind::Command;
                item.command = std::string(Input::CommandIds::ShowDesktop);
                entries.push_back(Entry(std::move(item), name, Tr("entry.desktop", L"Desktop")));
            }
            const std::wstring workspace = Tr("palette.kindWorkspace", L"Workspace");
            if (const auto name = CommandName(*input.commands, Input::CommandIds::WorkspaceSave); !name.empty())
            {
                PaletteItem item;
                item.kind    = PaletteKind::Command;
                item.command = std::string(Input::CommandIds::WorkspaceSave);
                entries.push_back(Entry(std::move(item), name, workspace));
            }
            for (std::size_t i = 0; i < input.commands->Count(); ++i)
            {
                const auto& info = input.commands->Info(static_cast<Input::CommandIndex>(i));
                if (!Input::WorkspaceTarget(info.id))
                    continue;
                PaletteItem item;
                item.kind    = PaletteKind::Command;
                item.command = info.id;
                entries.push_back(Entry(std::move(item), Common::ToUtf16(info.displayName), workspace));
            }
            for (const auto& action : input.actions)
            {
                if (!input.commands->Find(action.command))
                    continue;
                PaletteItem item;
                item.kind    = PaletteKind::Command;
                item.command = action.command;
                entries.push_back(
                    Entry(std::move(item), action.name,
                          Common::Localization::Format(Tr("palette.kindPlugin", L"Plugin: {0}"), {action.plugin})));
            }
        }

        for (const auto& desktop : input.desktops)
        {
            if (desktop.number == input.currentDesktop)
                continue;
            PaletteItem item;
            item.kind    = PaletteKind::Desktop;
            item.desktop = desktop.number;
            entries.push_back(
                Entry(std::move(item),
                      Common::Localization::Format(Tr("palette.goToDesktop", L"Go to {0}"),
                                                   {WindowModel::DesktopDisplayName(desktop.name, desktop.number)}),
                      Tr("palette.kindDesktop", L"Virtual desktop")));
        }

        std::vector<const LaunchableApp*> apps;
        apps.reserve(input.apps.size());
        for (const auto& app : input.apps)
        {
            if (!app.name.empty() && !app.appKey.empty())
                apps.push_back(&app);
        }
        std::stable_sort(apps.begin(), apps.end(), [](const LaunchableApp* a, const LaunchableApp* b)
                         { return _wcsicmp(a->name.c_str(), b->name.c_str()) < 0; });
        const std::wstring openApp = Tr("palette.kindApp", L"Open app");
        for (const auto* app : apps)
        {
            PaletteItem item;
            item.kind           = PaletteKind::Launch;
            item.app            = app->appKey;
            SwitcherEntry entry = Entry(std::move(item), app->name, openApp);
            // Loads the app's icon the way a window of it would (by its id in the Apps folder).
            entry.window.appUserModelId = app->appKey;
            entries.push_back(std::move(entry));
        }
        return entries;
    }
}
