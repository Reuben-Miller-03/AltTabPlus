#include "Desktops.h"

#include <ShObjIdl.h>
#include <ShellScalingApi.h>

#include <algorithm>
#include <cstring>
#include <numeric>

#include "AltTabPlus.Common/Localization.h"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")

namespace AltTabPlus::WindowModel
{
    // ---- Monitors -------------------------------------------------------------------------------

    std::vector<int> NumberMonitors(std::span<const RECT> bounds)
    {
        std::vector<std::size_t> order(bounds.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::stable_sort(order.begin(), order.end(),
                         [&](std::size_t a, std::size_t b)
                         {
                             if (bounds[a].left != bounds[b].left)
                                 return bounds[a].left < bounds[b].left;
                             return bounds[a].top < bounds[b].top;
                         });
        std::vector<int> numbers(bounds.size());
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            numbers[order[i]] = static_cast<int>(i) + 1;
        }
        return numbers;
    }

    std::vector<MonitorInfo> EnumerateMonitors()
    {
        std::vector<MonitorInfo> monitors;
        EnumDisplayMonitors(
            nullptr, nullptr,
            [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL
            {
                auto& list = *reinterpret_cast<std::vector<MonitorInfo>*>(data);
                MONITORINFO info{sizeof(info)};
                if (GetMonitorInfoW(monitor, &info))
                {
                    MonitorInfo entry;
                    entry.handle  = monitor;
                    entry.bounds  = info.rcMonitor;
                    entry.work    = info.rcWork;
                    entry.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
                    UINT dpiX = 96, dpiY = 96;
                    if (SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
                        entry.dpi = dpiX;
                    list.push_back(entry);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&monitors));
        std::vector<RECT> bounds;
        for (const auto& monitor : monitors)
            bounds.push_back(monitor.bounds);
        const auto numbers = NumberMonitors(bounds);
        for (std::size_t i = 0; i < monitors.size(); ++i)
            monitors[i].number = numbers[i];
        return monitors;
    }

    // ---- Virtual desktops -----------------------------------------------------------------------

    std::vector<GUID> ParseDesktopIds(std::span<const std::uint8_t> bytes)
    {
        std::vector<GUID> ids;
        for (std::size_t offset = 0; offset + sizeof(GUID) <= bytes.size(); offset += sizeof(GUID))
        {
            GUID id{};
            std::memcpy(&id, bytes.data() + offset, sizeof(GUID));
            ids.push_back(id);
        }
        return ids;
    }

    std::wstring DesktopDisplayName(const std::wstring& name, int number)
    {
        return name.empty() ? Common::Localization::Format(Common::Tr("desktop.numbered", L"Desktop {0}"),
                                                           {std::to_wstring(number)})
                            : name;
    }

    namespace
    {
        constexpr const wchar_t* kDesktopsKey =
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops";

        std::vector<std::uint8_t> ReadBinary(const wchar_t* key, const wchar_t* value)
        {
            DWORD size = 0;
            if (RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_BINARY, nullptr, nullptr, &size) !=
                    ERROR_SUCCESS ||
                size == 0)
                return {};
            std::vector<std::uint8_t> bytes(size);
            if (RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_BINARY, nullptr, bytes.data(), &size) !=
                ERROR_SUCCESS)
                return {};
            bytes.resize(size);
            return bytes;
        }

        std::wstring ReadString(const std::wstring& key, const wchar_t* value)
        {
            wchar_t buffer[256] = {};
            DWORD size          = sizeof(buffer);
            if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), value, RRF_RT_REG_SZ, nullptr, buffer, &size) !=
                ERROR_SUCCESS)
                return {};
            return buffer;
        }
    }

    struct Win32VirtualDesktops::Impl
    {
        bool comInitialized             = false;
        IVirtualDesktopManager* manager = nullptr;
    };

    Win32VirtualDesktops::Win32VirtualDesktops() : m_impl(new Impl)
    {
        m_impl->comInitialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&m_impl->manager))))
        {
            m_impl->manager = nullptr; // no virtual desktops (e.g. Windows Server without the shell)
        }
    }

    Win32VirtualDesktops::~Win32VirtualDesktops()
    {
        if (m_impl->manager)
            m_impl->manager->Release();
        if (m_impl->comInitialized)
            CoUninitialize();
        delete m_impl;
    }

    std::optional<GUID> Win32VirtualDesktops::DesktopOf(HWND window)
    {
        GUID id{};
        if (!m_impl->manager || FAILED(m_impl->manager->GetWindowDesktopId(window, &id)) || id == GUID{})
            return std::nullopt; // e.g. pinned to all desktops
        return id;
    }

    std::vector<DesktopInfo> Win32VirtualDesktops::Desktops()
    {
        std::vector<DesktopInfo> desktops;
        const auto ids = ParseDesktopIds(ReadBinary(kDesktopsKey, L"VirtualDesktopIDs"));
        for (std::size_t i = 0; i < ids.size(); ++i)
        {
            wchar_t text[64] = {};
            StringFromGUID2(ids[i], text, static_cast<int>(std::size(text)));
            const std::wstring name = ReadString(std::wstring(kDesktopsKey) + L"\\Desktops\\" + text, L"Name");
            const int number        = static_cast<int>(i) + 1;
            desktops.push_back({ids[i], number, DesktopDisplayName(name, number)});
        }
        return desktops;
    }

    std::optional<GUID> Win32VirtualDesktops::Current()
    {
        const auto ids = ParseDesktopIds(ReadBinary(kDesktopsKey, L"CurrentVirtualDesktop"));
        if (ids.empty())
            return std::nullopt;
        return ids.front();
    }

    namespace
    {
        // GDI device name ("\\\\.\\DISPLAY1") → that monitor's names.
        std::vector<std::pair<std::wstring, std::vector<std::wstring>>> DisplayNames()
        {
            std::vector<std::pair<std::wstring, std::vector<std::wstring>>> result;
            UINT32 pathCount = 0, modeCount = 0;
            if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
                return result;
            std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
            std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
            if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(),
                                   nullptr) != ERROR_SUCCESS)
                return result;
            paths.resize(pathCount);
            for (const auto& path : paths)
            {
                DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
                source.header.type      = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                source.header.size      = sizeof(source);
                source.header.adapterId = path.sourceInfo.adapterId;
                source.header.id        = path.sourceInfo.id;
                DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
                target.header.type      = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
                target.header.size      = sizeof(target);
                target.header.adapterId = path.targetInfo.adapterId;
                target.header.id        = path.targetInfo.id;
                if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
                    DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS)
                    continue;
                std::vector<std::wstring> names;
                if (target.monitorFriendlyDeviceName[0])
                    names.emplace_back(target.monitorFriendlyDeviceName);
                if (target.monitorDevicePath[0])
                    names.emplace_back(target.monitorDevicePath);
                result.emplace_back(source.viewGdiDeviceName, std::move(names));
            }
            return result;
        }
    }

    std::vector<std::wstring> MonitorNames(HMONITOR monitor)
    {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info))
            return {};
        for (auto& [device, names] : DisplayNames())
        {
            if (device == info.szDevice)
                return names;
        }
        return {};
    }

    std::vector<std::wstring> AllMonitorNames()
    {
        std::vector<std::wstring> all;
        for (auto& [device, names] : DisplayNames())
            all.insert(all.end(), names.begin(), names.end());
        return all;
    }
}
