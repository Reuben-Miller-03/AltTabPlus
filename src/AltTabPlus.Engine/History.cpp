#include "History.h"

#include <algorithm>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::Engine
{
    using Common::ToUtf16;
    using Common::ToUtf8;

    bool ClosedWindow::operator==(const ClosedWindow& other) const
    {
        return title == other.title && appKey == other.appKey && appName == other.appName && exePath == other.exePath &&
               appUserModelId == other.appUserModelId && processName == other.processName &&
               monitorNumber == other.monitorNumber && monitorName == other.monitorName &&
               EqualRect(&bounds, &other.bounds) && maximized == other.maximized && closedAt == other.closedAt;
    }

    void ClosedHistory::Add(ClosedWindow window)
    {
        if (window.exePath.empty() && window.appUserModelId.empty())
            return;
        std::erase_if(m_items, [&](const ClosedWindow& item)
                      { return item.appKey == window.appKey && item.title == window.title; });
        m_items.insert(m_items.begin(), std::move(window));
        if (m_items.size() > kCapacity)
            m_items.resize(kCapacity);
    }

    Settings::Json ClosedHistory::ToJson() const
    {
        Settings::Json items = Settings::Json::array();
        for (const auto& item : m_items)
        {
            items.push_back(
                {{"title", ToUtf8(item.title)},
                 {"appKey", ToUtf8(item.appKey)},
                 {"appName", ToUtf8(item.appName)},
                 {"exePath", ToUtf8(item.exePath)},
                 {"appUserModelId", ToUtf8(item.appUserModelId)},
                 {"processName", ToUtf8(item.processName)},
                 {"monitor", item.monitorNumber},
                 {"monitorName", ToUtf8(item.monitorName)},
                 {"bounds", {item.bounds.left, item.bounds.top, item.bounds.right, item.bounds.bottom}},
                 {"maximized", item.maximized},
                 {"closedAt",
                  std::chrono::duration_cast<std::chrono::seconds>(item.closedAt.time_since_epoch()).count()}});
        }
        return {{"version", 1}, {"closed", items}};
    }

    ClosedHistory ClosedHistory::FromJson(const Settings::Json& json)
    {
        ClosedHistory history;
        if (!json.is_object())
            return history;
        const auto closed = json.find("closed");
        if (closed == json.end() || !closed->is_array())
            return history;
        const auto text = [](const Settings::Json& item, const char* key)
        {
            const auto found = item.find(key);
            return found != item.end() && found->is_string() ? ToUtf16(found->get<std::string>()) : std::wstring();
        };
        for (const auto& item : *closed)
        {
            if (!item.is_object())
                continue;
            ClosedWindow window;
            window.title          = text(item, "title");
            window.appKey         = text(item, "appKey");
            window.appName        = text(item, "appName");
            window.exePath        = text(item, "exePath");
            window.appUserModelId = text(item, "appUserModelId");
            window.processName    = text(item, "processName");
            window.monitorName    = text(item, "monitorName");
            if (const auto monitor = item.find("monitor"); monitor != item.end() && monitor->is_number_integer())
                window.monitorNumber = monitor->get<int>();
            if (const auto bounds = item.find("bounds");
                bounds != item.end() && bounds->is_array() && bounds->size() == 4 &&
                std::all_of(bounds->begin(), bounds->end(), [](const auto& v) { return v.is_number_integer(); }))
            {
                window.bounds = {(*bounds)[0].get<LONG>(), (*bounds)[1].get<LONG>(), (*bounds)[2].get<LONG>(),
                                 (*bounds)[3].get<LONG>()};
            }
            if (const auto maximized = item.find("maximized"); maximized != item.end() && maximized->is_boolean())
                window.maximized = maximized->get<bool>();
            if (const auto at = item.find("closedAt"); at != item.end() && at->is_number_integer())
                window.closedAt = std::chrono::system_clock::time_point(std::chrono::seconds(at->get<long long>()));
            if (history.m_items.size() < kCapacity && (!window.exePath.empty() || !window.appUserModelId.empty()))
                history.m_items.push_back(std::move(window));
        }
        return history;
    }

    ClosedHistory ClosedHistory::Load(const std::filesystem::path& file)
    {
        const auto text = Settings::ReadTextFile(file);
        if (!text)
            return {};
        const auto parsed = Settings::ParseJson(*text);
        return parsed ? FromJson(*parsed.value) : ClosedHistory{};
    }

    bool ClosedHistory::Save(const std::filesystem::path& file) const
    {
        return Settings::WriteTextFileAtomic(file, Settings::DumpJson(ToJson()));
    }

    ClosedWindow ToClosedWindow(const WindowModel::WindowInfo& window, std::wstring appName,
                                std::chrono::system_clock::time_point closedAt)
    {
        ClosedWindow closed;
        closed.title          = window.title;
        closed.appName        = std::move(appName);
        closed.exePath        = window.exePath;
        closed.appUserModelId = window.appUserModelId;
        closed.appKey         = window.appUserModelId.empty() ? window.exePath : window.appUserModelId;
        closed.processName    = window.processName;
        closed.monitorNumber  = window.monitorNumber;
        closed.monitorName    = window.monitorName;
        closed.bounds         = window.bounds;
        closed.maximized      = window.state == WindowModel::WindowState::Maximized;
        closed.closedAt       = closedAt;
        return closed;
    }

    std::vector<SwitcherEntry> BuildClosedEntries(const ClosedHistory& history)
    {
        using Common::Localization::Format;
        using Common::Localization::Tr;
        std::vector<SwitcherEntry> entries;
        entries.reserve(history.Items().size());
        for (const auto& item : history.Items())
        {
            SwitcherEntry entry;
            entry.kind                  = EntryKind::Closed;
            entry.window.title          = item.title;
            entry.window.exePath        = item.exePath;
            entry.window.appUserModelId = item.appUserModelId;
            entry.window.processName    = item.processName;
            entry.window.monitorNumber  = item.monitorNumber;
            entry.window.monitorName    = item.monitorName;
            entry.window.bounds         = item.bounds;
            const std::wstring app      = item.appName.empty() ? item.processName : item.appName;
            entry.displayName           = Format(Tr("history.start", L"Start {0}"), {app});
            entry.closedAt              = item.closedAt;
            PaletteItem launch;
            launch.kind   = PaletteKind::Launch;
            launch.app    = item.appUserModelId.empty() ? item.exePath : item.appUserModelId;
            entry.palette = std::make_shared<const PaletteItem>(std::move(launch));
            entries.push_back(std::move(entry));
        }
        return entries;
    }
}
