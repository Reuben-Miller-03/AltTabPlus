#include "StartApps.h"

#include <Windows.h>
#include <KnownFolders.h>
#include <ShObjIdl.h>
#include <ShlObj.h>

#include <algorithm>
#include <cwctype>
#include <set>

#include "AltTabPlus.Common/Log.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::Engine
{
    namespace
    {
        std::wstring Lower(std::wstring text)
        {
            for (auto& c : text)
                c = static_cast<wchar_t>(std::towlower(c));
            return text;
        }

        template <typename T> struct ComPtr
        {
            T* p = nullptr;
            ~ComPtr()
            {
                if (p)
                    p->Release();
            }
            T** operator&() { return &p; }
            T* operator->() const { return p; }
        };

        std::wstring DisplayName(IShellItem* item, SIGDN kind)
        {
            LPWSTR text = nullptr;
            if (FAILED(item->GetDisplayName(kind, &text)) || !text)
                return {};
            std::wstring result(text);
            CoTaskMemFree(text);
            return result;
        }
    }

    bool IsLaunchableApp(const std::wstring& name, const std::wstring& id)
    {
        if (name.empty() || id.empty())
            return false;
        const std::wstring lowerName = Lower(name);
        const std::wstring lowerId   = Lower(id);
        for (const wchar_t* word : {L"uninstall", L"read me", L"readme"})
        {
            if (lowerName.find(word) != std::wstring::npos)
                return false;
        }
        if (lowerId.starts_with(L"http:") || lowerId.starts_with(L"https:") || lowerId.starts_with(L"mailto:"))
            return false;
        for (const wchar_t* extension : {L".url", L".txt", L".chm", L".htm", L".html", L".pdf", L".rtf", L".ini"})
        {
            if (lowerId.ends_with(extension))
                return false;
        }
        return true;
    }

    std::vector<LaunchableApp> ListStartApps()
    {
        std::vector<LaunchableApp> apps;
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        {
            ComPtr<IShellItem> folder;
            ComPtr<IEnumShellItems> items;
            if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&folder))) &&
                SUCCEEDED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items))))
            {
                std::set<std::wstring> seen;
                for (;;)
                {
                    ComPtr<IShellItem> item;
                    if (items->Next(1, &item, nullptr) != S_OK)
                        break;
                    // The parsing name inside the Apps folder is the id shell:AppsFolder\<id> opens.
                    std::wstring name = DisplayName(item.p, SIGDN_NORMALDISPLAY);
                    std::wstring id   = DisplayName(item.p, SIGDN_PARENTRELATIVEPARSING);
                    if (IsLaunchableApp(name, id) && seen.insert(Lower(id)).second)
                        apps.push_back({std::move(name), std::move(id)});
                }
            }
            else
            {
                ATP_LOG_WARN("Couldn't read the list of apps for the command palette");
            }
        }
        if (com)
            CoUninitialize();
        return apps;
    }

    StartAppsCache::~StartAppsCache()
    {
        if (m_worker.joinable())
            m_worker.join();
    }

    std::vector<LaunchableApp> StartAppsCache::Get()
    {
        bool stale = false;
        std::vector<LaunchableApp> apps;
        {
            std::lock_guard lock(m_lock);
            apps  = m_apps;
            stale = !m_scanned || std::chrono::steady_clock::now() - m_scannedAt > m_maxAge;
        }
        if (stale)
            Refresh();
        return apps;
    }

    void StartAppsCache::Refresh()
    {
        if (m_running.exchange(true))
            return;
        if (m_worker.joinable())
            m_worker.join(); // the previous scan has finished (m_running was false)
        m_worker = std::thread(
            [this]
            {
                auto apps               = ListStartApps();
                const std::size_t count = apps.size();
                {
                    std::lock_guard lock(m_lock);
                    m_apps      = std::move(apps);
                    m_scannedAt = std::chrono::steady_clock::now();
                    m_scanned   = true;
                }
                ATP_LOG_DEBUG("Command palette: {} apps", count);
                m_running = false;
            });
    }
}
