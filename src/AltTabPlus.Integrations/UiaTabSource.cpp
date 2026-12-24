#include "UiaTabSource.h"

#include <ole2.h> // WIN32_LEAN_AND_MEAN leaves out what UIAutomation.h needs
#include <UIAutomation.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>

#include "AltTabPlus.Common/StringConvert.h"
#include "ExtensionBridge.h"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

using Microsoft::WRL::ComPtr;

namespace AltTabPlus::Integrations
{
    namespace
    {
        constexpr HRESULT kUiaTimeout = static_cast<HRESULT>(0x80131505); // UIA_E_TIMEOUT

        std::wstring RuntimeIdText(SAFEARRAY* array)
        {
            std::wstring text;
            if (!array)
                return text;
            LONG lower = 0, upper = -1;
            SafeArrayGetLBound(array, 1, &lower);
            SafeArrayGetUBound(array, 1, &upper);
            for (LONG i = lower; i <= upper; ++i)
            {
                int value = 0;
                if (SUCCEEDED(SafeArrayGetElement(array, &i, &value)))
                {
                    if (!text.empty())
                        text += L'.';
                    text += std::to_wstring(value);
                }
            }
            return text;
        }

        std::wstring RuntimeIdOf(IUIAutomationElement* element)
        {
            SAFEARRAY* array = nullptr;
            if (FAILED(element->GetRuntimeId(&array)) || !array)
                return {};
            auto text = RuntimeIdText(array);
            SafeArrayDestroy(array);
            return text;
        }

        std::wstring Text(BSTR value)
        {
            std::wstring text = value ? std::wstring(value, SysStringLen(value)) : std::wstring();
            SysFreeString(value);
            return text;
        }

        std::string ErrorText(HRESULT hr)
        {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "HRESULT 0x%08lX", static_cast<unsigned long>(hr));
            return buffer;
        }
    }

    std::vector<TabInfo> TabsFromRecords(const std::vector<UiaRecord>& records)
    {
        std::vector<TabInfo> tabs;
        for (const auto& record : records)
        {
            if (record.controlType != kUiaTabItem || record.runtimeId.empty())
                continue;
            TabInfo tab;
            tab.id       = record.runtimeId;
            tab.title    = CleanTabTitle(record.name);
            tab.index    = static_cast<int>(tabs.size());
            tab.selected = record.selected;
            tabs.push_back(std::move(tab));
        }
        return tabs;
    }

    Settings::Json RecordsToJson(const std::vector<UiaRecord>& records)
    {
        Settings::Json elements = Settings::Json::array();
        for (const auto& record : records)
        {
            elements.push_back({{"type", record.controlType},
                                {"class", Common::ToUtf8(record.className)},
                                {"name", Common::ToUtf8(record.name)},
                                {"id", Common::ToUtf8(record.runtimeId)},
                                {"selected", record.selected}});
        }
        return Settings::Json{{"elements", elements}};
    }

    std::vector<UiaRecord> RecordsFromJson(const Settings::Json& json)
    {
        std::vector<UiaRecord> records;
        const auto found = json.find("elements");
        if (found == json.end() || !found->is_array())
            return records;
        for (const auto& element : *found)
        {
            UiaRecord record;
            record.controlType = element.value("type", 0);
            record.className   = Common::ToUtf16(element.value("class", std::string()));
            record.name        = Common::ToUtf16(element.value("name", std::string()));
            record.runtimeId   = Common::ToUtf16(element.value("id", std::string()));
            record.selected    = element.value("selected", false);
            records.push_back(std::move(record));
        }
        return records;
    }

    // ---- UI Automation ---------------------------------------------------------------------

    UiaTabSource::UiaTabSource(TabSourceInfo info, std::vector<std::wstring> stripPath)
        : m_info(std::move(info)), m_stripPath(std::move(stripPath))
    {
    }

    UiaTabSource::~UiaTabSource()
    {
        Release();
    }

    void UiaTabSource::Release()
    {
        if (m_automation)
        {
            m_automation->Release();
            m_automation = nullptr;
        }
    }

    IUIAutomation2* UiaTabSource::Automation(std::chrono::milliseconds deadline)
    {
        if (!m_automation)
        {
            IUIAutomation2* automation = nullptr;
            if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&automation))))
            {
                return nullptr;
            }
            m_automation = automation;
        }
        const auto ms = static_cast<DWORD>(std::max<long long>(1, deadline.count()));
        m_automation->put_ConnectionTimeout(ms);
        m_automation->put_TransactionTimeout(ms);
        return m_automation;
    }

    IUIAutomationElement* UiaTabSource::FindStrip(HWND window, long* hr)
    {
        *hr = S_OK;
        ComPtr<IUIAutomationElement> current;
        if (FAILED(*hr = m_automation->ElementFromHandle(window, &current)) || !current)
            return nullptr;

        const auto byClass = [&](const std::wstring& name, ComPtr<IUIAutomationCondition>& out)
        {
            VARIANT value;
            value.vt      = VT_BSTR;
            value.bstrVal = SysAllocString(name.c_str());
            *hr           = m_automation->CreatePropertyCondition(UIA_ClassNamePropertyId, value, &out);
            VariantClear(&value);
            return SUCCEEDED(*hr);
        };

        if (m_stripPath.empty())
        {
            VARIANT value;
            value.vt   = VT_I4;
            value.lVal = kUiaTab;
            ComPtr<IUIAutomationCondition> condition;
            if (FAILED(*hr = m_automation->CreatePropertyCondition(UIA_ControlTypePropertyId, value, &condition)))
                return nullptr;
            IUIAutomationElement* strip = nullptr;
            *hr                         = current->FindFirst(TreeScope_Descendants, condition.Get(), &strip);
            return strip;
        }

        for (std::size_t step = 0; step < m_stripPath.size(); ++step)
        {
            ComPtr<IUIAutomationCondition> condition;
            if (!byClass(m_stripPath[step], condition))
                return nullptr;
            ComPtr<IUIAutomationElement> next;
            *hr = current->FindFirst(TreeScope_Children, condition.Get(), &next);
            if (FAILED(*hr))
                return nullptr;
            if (!next)
            {
                // The app moved things around: look for the strip itself below the last step found.
                ComPtr<IUIAutomationCondition> strip;
                if (!byClass(m_stripPath.back(), strip))
                    return nullptr;
                IUIAutomationElement* found = nullptr;
                *hr                         = current->FindFirst(TreeScope_Descendants, strip.Get(), &found);
                return found;
            }
            current = next;
        }
        return current.Detach();
    }

    TabReadResult UiaTabSource::ReadTabs(HWND window, std::chrono::milliseconds deadline)
    {
        TabReadResult result;
        std::string error;
        const auto records = Record(window, deadline, &error);
        if (!records)
        {
            result.status = error.empty()        ? TabReadStatus::Unsupported
                            : error == "timeout" ? TabReadStatus::TimedOut
                                                 : TabReadStatus::Failed;
            result.error  = error;
            return result;
        }
        result.status = TabReadStatus::Ok;
        result.tabs   = TabsFromRecords(*records);
        return result;
    }

    std::optional<std::vector<UiaRecord>> UiaTabSource::Record(HWND window, std::chrono::milliseconds deadline,
                                                               std::string* error)
    {
        const auto fail = [&](HRESULT hr) -> std::optional<std::vector<UiaRecord>>
        {
            if (error)
                *error = hr == kUiaTimeout ? "timeout" : FAILED(hr) ? ErrorText(hr) : std::string();
            return std::nullopt;
        };
        if (!Automation(deadline))
            return fail(E_NOINTERFACE);

        long hr = S_OK;
        ComPtr<IUIAutomationElement> strip;
        strip.Attach(FindStrip(window, &hr));
        if (!strip)
            return fail(hr);

        ComPtr<IUIAutomationCacheRequest> cache;
        if (FAILED(hr = m_automation->CreateCacheRequest(&cache)))
            return fail(hr);
        for (const PROPERTYID property : {UIA_NamePropertyId, UIA_ClassNamePropertyId, UIA_ControlTypePropertyId,
                                          UIA_RuntimeIdPropertyId, UIA_SelectionItemIsSelectedPropertyId})
        {
            cache->AddProperty(property);
        }

        VARIANT type;
        type.vt   = VT_I4;
        type.lVal = kUiaTabItem;
        ComPtr<IUIAutomationCondition> isTab;
        if (FAILED(hr = m_automation->CreatePropertyCondition(UIA_ControlTypePropertyId, type, &isTab)))
            return fail(hr);
        ComPtr<IUIAutomationElementArray> found;
        if (FAILED(hr = strip->FindAllBuildCache(TreeScope_Descendants, isTab.Get(), cache.Get(), &found)) || !found)
            return fail(hr);

        int count = 0;
        found->get_Length(&count);
        std::vector<UiaRecord> records;
        records.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            ComPtr<IUIAutomationElement> element;
            if (FAILED(found->GetElement(i, &element)) || !element)
                continue;
            UiaRecord record;
            BSTR text = nullptr;
            if (SUCCEEDED(element->get_CachedName(&text)))
                record.name = Text(text);
            text = nullptr;
            if (SUCCEEDED(element->get_CachedClassName(&text)))
                record.className = Text(text);
            CONTROLTYPEID controlType = 0;
            element->get_CachedControlType(&controlType);
            record.controlType = controlType;
            VARIANT value;
            VariantInit(&value);
            if (SUCCEEDED(element->GetCachedPropertyValue(UIA_RuntimeIdPropertyId, &value)) &&
                value.vt == (VT_I4 | VT_ARRAY))
            {
                record.runtimeId = RuntimeIdText(value.parray);
            }
            VariantClear(&value);
            if (SUCCEEDED(element->GetCachedPropertyValue(UIA_SelectionItemIsSelectedPropertyId, &value)) &&
                value.vt == VT_BOOL)
            {
                record.selected = value.boolVal != VARIANT_FALSE;
            }
            VariantClear(&value);
            records.push_back(std::move(record));
        }
        return records;
    }

    IUIAutomationElement* UiaTabSource::FindTab(HWND window, const std::wstring& tabId, long* hr)
    {
        ComPtr<IUIAutomationElement> strip;
        strip.Attach(FindStrip(window, hr));
        if (!strip)
            return nullptr;
        VARIANT type;
        type.vt   = VT_I4;
        type.lVal = kUiaTabItem;
        ComPtr<IUIAutomationCondition> isTab;
        if (FAILED(*hr = m_automation->CreatePropertyCondition(UIA_ControlTypePropertyId, type, &isTab)))
            return nullptr;
        ComPtr<IUIAutomationElementArray> found;
        if (FAILED(*hr = strip->FindAll(TreeScope_Descendants, isTab.Get(), &found)) || !found)
            return nullptr;
        int count = 0;
        found->get_Length(&count);
        for (int i = 0; i < count; ++i)
        {
            ComPtr<IUIAutomationElement> element;
            if (SUCCEEDED(found->GetElement(i, &element)) && element && RuntimeIdOf(element.Get()) == tabId)
                return element.Detach();
        }
        return nullptr;
    }

    bool UiaTabSource::Activate(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline)
    {
        if (!Automation(deadline))
            return false;
        long hr = S_OK;
        ComPtr<IUIAutomationElement> tab;
        tab.Attach(FindTab(window, tabId, &hr));
        if (!tab)
            return false;
        // Select, else the default action (what a click does), else Invoke.
        ComPtr<IUIAutomationSelectionItemPattern> selection;
        if (SUCCEEDED(tab->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&selection))) && selection &&
            SUCCEEDED(selection->Select()))
        {
            return true;
        }
        ComPtr<IUIAutomationLegacyIAccessiblePattern> legacy;
        if (SUCCEEDED(tab->GetCurrentPatternAs(UIA_LegacyIAccessiblePatternId, IID_PPV_ARGS(&legacy))) && legacy &&
            SUCCEEDED(legacy->DoDefaultAction()))
        {
            return true;
        }
        ComPtr<IUIAutomationInvokePattern> invoke;
        return SUCCEEDED(tab->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke))) && invoke &&
               SUCCEEDED(invoke->Invoke());
    }

    bool UiaTabSource::Close(HWND window, const std::wstring& tabId, std::chrono::milliseconds deadline)
    {
        if (!Automation(deadline))
            return false;
        long hr = S_OK;
        ComPtr<IUIAutomationElement> tab;
        tab.Attach(FindTab(window, tabId, &hr));
        if (!tab)
            return false;
        // The tab's own close button ("Close", "Close tab", "Close Tab").
        VARIANT type;
        type.vt   = VT_I4;
        type.lVal = UIA_ButtonControlTypeId;
        ComPtr<IUIAutomationCondition> isButton;
        ComPtr<IUIAutomationElementArray> buttons;
        if (FAILED(m_automation->CreatePropertyCondition(UIA_ControlTypePropertyId, type, &isButton)) ||
            FAILED(tab->FindAll(TreeScope_Descendants, isButton.Get(), &buttons)) || !buttons)
        {
            return false;
        }
        int count = 0;
        buttons->get_Length(&count);
        for (int i = 0; i < count; ++i)
        {
            ComPtr<IUIAutomationElement> button;
            BSTR name = nullptr;
            if (FAILED(buttons->GetElement(i, &button)) || !button || FAILED(button->get_CurrentName(&name)))
                continue;
            const std::wstring text = Text(name);
            if (!text.starts_with(L"Close"))
                continue;
            ComPtr<IUIAutomationInvokePattern> invoke;
            if (SUCCEEDED(button->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke))) && invoke)
                return SUCCEEDED(invoke->Invoke());
        }
        return false;
    }

    // ---- The apps --------------------------------------------------------------------------

    std::vector<std::unique_ptr<ITabSource>> BuiltInTabSources()
    {
        std::vector<std::unique_ptr<ITabSource>> sources;
        // Checked with Edge 156: tabs are TabItems (class EdgeTab) in this path.
        sources.push_back(std::make_unique<UiaTabSource>(
            TabSourceInfo{"edge", L"Microsoft Edge", {L"msedge.exe"}, {L"Chrome_WidgetWin_1"}, true, 156},
            std::vector<std::wstring>{L"BrowserRootView", L"NonClientView", L"EdgeBrowserFrameViewWin", L"BrowserView",
                                      L"EdgeTabStripRegionView", L"EdgeTabStrip"}));
        // Chromium's own browser view. Checked with Chrome 159: reading, selecting and closing.
        sources.push_back(std::make_unique<UiaTabSource>(
            TabSourceInfo{"chrome",
                          L"Google Chrome, Brave, Vivaldi",
                          {L"chrome.exe", L"brave.exe", L"vivaldi.exe"},
                          {L"Chrome_WidgetWin_1"},
                          true},
            std::vector<std::wstring>{L"BrowserRootView", L"NonClientView", L"GlassBrowserFrameView", L"BrowserView",
                                      L"TopContainerView", L"TabStripRegionView", L"TabStrip"}));
        // Checked on Windows 11 24H2: a WinUI TabView in the title bar.
        sources.push_back(std::make_unique<UiaTabSource>(
            TabSourceInfo{"explorer", L"File Explorer", {L"explorer.exe"}, {L"CabinetWClass"}, true},
            std::vector<std::wstring>{L"Microsoft.UI.Content.DesktopChildSiteBridge", L"InputSiteWindowClass",
                                      L"Microsoft.UI.Xaml.Controls.TabView"}));
        // The first Tab control in the window. Terminal checked (Windows 11 25H2); the others not yet.
        sources.push_back(GenericTabSource(
            {"terminal", L"Windows Terminal", {L"windowsterminal.exe"}, {L"CASCADIA_HOSTING_WINDOW_CLASS"}, true}));
        sources.push_back(GenericTabSource({"notepad", L"Notepad", {L"notepad.exe"}, {L"Notepad"}, false}));
        sources.push_back(GenericTabSource({"firefox", L"Firefox", {L"firefox.exe"}, {L"MozillaWindowClass"}, false}));
        return sources;
    }

    std::vector<TabSourceInfo> BuiltInTabSourceInfos()
    {
        std::vector<TabSourceInfo> infos{ExtensionTabSourceInfo()}; // first, as EngineCore orders them
        for (const auto& source : BuiltInTabSources())
            infos.push_back(source->Info());
        return infos;
    }

    std::unique_ptr<ITabSource> GenericTabSource(TabSourceInfo info)
    {
        return std::make_unique<UiaTabSource>(std::move(info), std::vector<std::wstring>{});
    }
}
