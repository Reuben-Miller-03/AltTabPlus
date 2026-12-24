#pragma once

#include <Windows.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "Tabs.h"

struct IUIAutomation2;
struct IUIAutomationElement;

namespace AltTabPlus::Integrations
{
    // One UI Automation element of a tab strip, as read (or as recorded for tests).
    struct UiaRecord
    {
        int controlType = 0; // UIA_*ControlTypeId (50019 = TabItem)
        std::wstring className;
        std::wstring name;
        std::wstring runtimeId; // "42.1234.4.0"
        bool selected = false;

        bool operator==(const UiaRecord&) const = default;
    };

    inline constexpr int kUiaTabItem = 50019; // UIA_TabItemControlTypeId
    inline constexpr int kUiaTab     = 50018; // UIA_TabControlTypeId

    // The tabs in a strip's elements: its TabItems in order, with browser states removed from
    // their names. Pure, so recorded strips of each supported app are unit-tested.
    std::vector<TabInfo> TabsFromRecords(const std::vector<UiaRecord>& records);

    // Recorded strips for tests: {"app", "version", "elements": [{"type", "class", "name", "id",
    // "selected"}]}.
    Settings::Json RecordsToJson(const std::vector<UiaRecord>& records);
    std::vector<UiaRecord> RecordsFromJson(const Settings::Json& json);

    // Reads tab strips through UI Automation. Finds the strip by
    // walking `stripPath` (class names, one level at a time from the window; cheap, and it keeps
    // away from web content, which a whole-tree search would wake up), falling back to a search
    // for the last class name; with an empty path, the window's first Tab control. Then reads
    // the TabItems under it. Every call has a deadline (UIA transaction timeout).
    //
    // Integrations thread only (COM MTA). Release() before that thread uninitialises COM.
    class UiaTabSource final : public ITabSource
    {
    public:
        UiaTabSource(TabSourceInfo info, std::vector<std::wstring> stripPath);
        ~UiaTabSource() override;

        const TabSourceInfo& Info() const override { return m_info; }
        TabReadResult ReadTabs(HWND window, std::chrono::milliseconds deadline) override;
        bool Activate(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline) override;
        bool Close(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline) override;
        void Release() override;

        // The raw elements of the window's strip (to record test data). Null if none was found.
        std::optional<std::vector<UiaRecord>> Record(HWND window, std::chrono::milliseconds deadline,
                                                     std::string* error = nullptr);

    private:
        IUIAutomation2* Automation(std::chrono::milliseconds deadline);
        IUIAutomationElement* FindStrip(HWND window, long* hr); // caller releases
        IUIAutomationElement* FindTab(HWND window, const std::wstring& tabId, long* hr);

        TabSourceInfo m_info;
        std::vector<std::wstring> m_stripPath;
        IUIAutomation2* m_automation = nullptr;
    };

    // The tab sources AltTabPlus knows (Edge, Chrome-family browsers, File Explorer, Windows
    // Terminal, Notepad, Firefox), in a fixed order. TabSourceInfo::verified
    // says which were checked.
    std::vector<std::unique_ptr<ITabSource>> BuiltInTabSources();
    std::vector<TabSourceInfo> BuiltInTabSourceInfos(); // their Info(), without keeping the sources
    // Same, for the generic Tab-control reader on any exe (the TabFixture test app).
    std::unique_ptr<ITabSource> GenericTabSource(TabSourceInfo info);
}
