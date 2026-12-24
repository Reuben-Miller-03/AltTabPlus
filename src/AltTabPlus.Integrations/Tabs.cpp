#include "Tabs.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <vector>

#pragma comment(lib, "version.lib")

namespace AltTabPlus::Integrations
{
    bool ITabSource::AppliesTo(const WindowModel::WindowInfo& window) const
    {
        const auto& info = Info();
        const auto exe   = ExeName(window.exePath.empty() ? window.processName : window.exePath);
        if (std::find(info.processes.begin(), info.processes.end(), exe) == info.processes.end())
        {
            return false;
        }
        return info.classNames.empty() ||
               std::find(info.classNames.begin(), info.classNames.end(), window.className) != info.classNames.end();
    }

    int ExeMajorVersion(const std::wstring& path)
    {
        DWORD ignored    = 0;
        const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
        if (size == 0)
            return 0;
        std::vector<std::byte> data(size);
        VS_FIXEDFILEINFO* info = nullptr;
        UINT length            = 0;
        if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()) ||
            !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info)
        {
            return 0;
        }
        return static_cast<int>(HIWORD(info->dwFileVersionMS));
    }

    std::wstring ExeName(std::wstring_view path)
    {
        const auto slash = path.find_last_of(L"\\/");
        std::wstring name(slash == std::wstring_view::npos ? path : path.substr(slash + 1));
        std::transform(name.begin(), name.end(), name.begin(),
                       [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        return name;
    }

    namespace
    {
        bool EndsWithMemorySize(std::wstring_view text)
        {
            // "930 MB", "1.2 GB", "1,024 KB"
            if (text.size() < 4)
                return false;
            const auto unit = text.substr(text.size() - 2);
            if (unit != L"KB" && unit != L"MB" && unit != L"GB")
                return false;
            text.remove_suffix(2);
            while (!text.empty() && text.back() == L' ')
                text.remove_suffix(1);
            if (text.empty() || !std::iswdigit(text.back()))
                return false;
            return true;
        }
    }

    std::wstring CleanTabTitle(std::wstring_view name)
    {
        // States Chromium appends to a tab's name, each after " - ".
        static constexpr std::array<std::wstring_view, 12> kStates = {
            L"Audio playing", L"Audio muted",       L"Tab muted",
            L"Muted",         L"Network error",     L"Crashed",
            L"Pinned",        L"Sleeping",          L"Recording video",
            L"Camera in use", L"Microphone in use", L"Sharing your screen",
        };
        std::wstring_view text = name;
        for (bool changed = true; changed;)
        {
            changed         = false;
            const auto dash = text.rfind(L" - ");
            if (dash == std::wstring_view::npos || dash == 0)
                break;
            const auto tail = text.substr(dash + 3);
            if (EndsWithMemorySize(tail))
            {
                // "… - High memory usage - 930 MB": drop the size, then its label below.
                text    = text.substr(0, dash);
                changed = true;
                continue;
            }
            if (tail == L"High memory usage" || tail == L"Memory usage" ||
                std::find(kStates.begin(), kStates.end(), tail) != kStates.end())
            {
                text    = text.substr(0, dash);
                changed = true;
            }
        }
        while (!text.empty() && text.back() == L' ')
            text.remove_suffix(1);
        return std::wstring(text);
    }
}
