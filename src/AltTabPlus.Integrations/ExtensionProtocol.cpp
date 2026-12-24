#include "ExtensionProtocol.h"

#include <wincrypt.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Settings/Json.h"
#include "NativeMessaging.h"

#pragma comment(lib, "crypt32.lib")

namespace AltTabPlus::Integrations
{
    using Settings::Json;

    std::wstring BrowserWindow::ActiveTitle() const
    {
        for (const auto& tab : tabs)
        {
            if (tab.active)
                return tab.title;
        }
        return {};
    }

    namespace
    {
        std::int64_t Integer(const Json& object, const char* key, std::int64_t fallback = 0)
        {
            const auto it = object.find(key);
            if (it == object.end() || !it->is_number())
                return fallback;
            if (it->is_number_float())
            {
                const double value = it->get<double>();
                return std::isfinite(value) && std::abs(value) < 9.0e15 ? static_cast<std::int64_t>(value) : fallback;
            }
            return it->is_number_unsigned() ? static_cast<std::int64_t>(std::min<std::uint64_t>(
                                                  it->get<std::uint64_t>(), static_cast<std::uint64_t>(INT64_MAX)))
                                            : it->get<std::int64_t>();
        }

        int Small(const Json& object, const char* key)
        {
            return static_cast<int>(std::clamp<std::int64_t>(Integer(object, key), -1'000'000, 1'000'000));
        }

        bool Flag(const Json& object, const char* key)
        {
            const auto it = object.find(key);
            return it != object.end() && it->is_boolean() && it->get<bool>();
        }

        std::wstring Text(const Json& object, const char* key)
        {
            const auto it = object.find(key);
            if (it == object.end() || !it->is_string())
                return {};
            std::wstring text = Common::ToUtf16(it->get_ref<const std::string&>());
            if (text.size() > kMaxTitleLength)
                text.resize(kMaxTitleLength);
            return text;
        }

        std::string Plain(const Json& object, const char* key, std::size_t maxLength)
        {
            const auto it = object.find(key);
            if (it == object.end() || !it->is_string() || it->get_ref<const std::string&>().size() > maxLength)
                return {};
            return it->get_ref<const std::string&>();
        }

        // Exactly `count` bytes of base64, or nothing.
        std::vector<std::uint8_t> Base64(const std::string& text, std::size_t count)
        {
            DWORD size = 0;
            std::vector<std::uint8_t> bytes(count);
            size = static_cast<DWORD>(count);
            if (text.size() > count * 2 ||
                !CryptStringToBinaryA(text.data(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64, bytes.data(),
                                      &size, nullptr, nullptr) ||
                size != count)
                return {};
            return bytes;
        }

        std::shared_ptr<const WindowModel::AppIcon> SiteIcon(const std::vector<std::uint8_t>& rgba)
        {
            auto icon          = std::make_shared<WindowModel::AppIcon>();
            icon->image.width  = kSiteIconSize;
            icon->image.height = kSiteIconSize;
            icon->image.pixels.reserve(rgba.size() / 4);
            bool visible = false;
            for (std::size_t i = 0; i + 3 < rgba.size(); i += 4)
            {
                visible |= rgba[i + 3] != 0;
                icon->image.pixels.push_back(static_cast<std::uint32_t>(rgba[i + 3]) << 24 |
                                             static_cast<std::uint32_t>(rgba[i]) << 16 |
                                             static_cast<std::uint32_t>(rgba[i + 1]) << 8 | rgba[i + 2]);
            }
            if (!visible)
                return nullptr;
            icon->dominantColor = WindowModel::DominantColor(icon->image);
            return icon;
        }
    }

    bool IsWebAddress(std::string_view address)
    {
        if (address.size() > kMaxAddressLength || !(address.starts_with("https://") || address.starts_with("http://")))
            return false;
        return std::all_of(
            address.begin(), address.end(), [](char c)
            { return c > 0x20 && c < 0x7F && std::string_view("\"<>\\^`{|}").find(c) == std::string_view::npos; });
    }

    ExtensionMessage ParseExtensionMessage(std::string_view json)
    {
        ExtensionMessage message;
        auto parsed = Settings::ParseJson(json);
        if (!parsed || !parsed.value->is_object())
        {
            message.error = parsed ? "not an object" : parsed.error;
            return message;
        }
        const Json& root = *parsed.value;
        const auto type  = root.find("type");
        if (type == root.end() || !type->is_string())
        {
            message.error = "no type";
            return message;
        }
        const std::string& kind = type->get_ref<const std::string&>();
        if (kind == "hello")
        {
            message.kind       = ExtensionMessage::Kind::Hello;
            message.browserPid = static_cast<DWORD>(std::clamp<std::int64_t>(Integer(root, "browserPid"), 0, MAXDWORD));
            message.browserExe = Text(root, "browserExe");
            message.editor     = Flag(root, "editor");
            return message;
        }
        if (kind == "icons")
        {
            message.kind     = ExtensionMessage::Kind::Icons;
            const auto icons = root.find("icons");
            if (icons == root.end() || !icons->is_array())
                return message;
            for (const auto& item : *icons)
            {
                if (message.icons.size() >= kMaxIconsPerClient)
                    break;
                if (!item.is_object())
                    continue;
                const std::string key = Plain(item, "key", 64);
                const auto rgba       = Base64(Plain(item, "rgba", 16 * 1024), kSiteIconSize * kSiteIconSize * 4);
                if (key.empty() || rgba.empty())
                    continue;
                if (auto icon = SiteIcon(rgba))
                    message.icons[key] = std::move(icon);
            }
            return message;
        }
        if (kind != "state")
        {
            message.error = "unknown type " + kind.substr(0, 40);
            return message;
        }
        message.kind       = ExtensionMessage::Kind::State;
        const auto windows = root.find("windows");
        if (windows == root.end() || !windows->is_array())
            return message;
        for (const auto& item : *windows)
        {
            if (message.windows.size() >= kMaxBrowserWindows)
                break;
            if (!item.is_object())
                continue;
            BrowserWindow window;
            window.id        = Integer(item, "id", -1);
            window.name      = Text(item, "name");
            window.focused   = Flag(item, "focused");
            window.minimized = Flag(item, "minimized");
            window.left      = Small(item, "left");
            window.top       = Small(item, "top");
            window.width     = Small(item, "width");
            window.height    = Small(item, "height");
            if (window.id < 0)
                continue;
            const auto tabs = item.find("tabs");
            if (tabs != item.end() && tabs->is_array())
            {
                std::set<std::int64_t> ids;
                for (const auto& tabItem : *tabs)
                {
                    if (window.tabs.size() >= kMaxTabsPerWindow)
                        break;
                    if (!tabItem.is_object())
                        continue;
                    BrowserTab tab;
                    tab.id      = Integer(tabItem, "id", -1);
                    tab.index   = Small(tabItem, "index");
                    tab.title   = Text(tabItem, "title");
                    tab.active  = Flag(tabItem, "active");
                    tab.iconKey = Plain(tabItem, "icon", 64);
                    tab.address = Plain(tabItem, "url", kMaxAddressLength);
                    if (!IsWebAddress(tab.address))
                        tab.address.clear();
                    if (tab.id >= 0 && ids.insert(tab.id).second)
                        window.tabs.push_back(std::move(tab));
                }
            }
            std::sort(window.tabs.begin(), window.tabs.end(),
                      [](const BrowserTab& a, const BrowserTab& b) { return a.index < b.index; });
            message.windows.push_back(std::move(window));
        }
        return message;
    }

    std::string ActivateTabCommand(std::int64_t windowId, std::int64_t tabId)
    {
        return "{\"type\":\"activate\",\"windowId\":" + std::to_string(windowId) +
               ",\"tabId\":" + std::to_string(tabId) + "}";
    }

    std::string CloseTabCommand(std::int64_t tabId)
    {
        return "{\"type\":\"close\",\"tabId\":" + std::to_string(tabId) + "}";
    }

    std::string OptionsCommand(bool icons, bool addresses)
    {
        return std::string("{\"type\":\"options\",\"icons\":") + (icons ? "true" : "false") +
               ",\"addresses\":" + (addresses ? "true" : "false") + "}";
    }

    namespace
    {
        constexpr int kAccept = 60;

        int Score(const BrowserWindow& window, const WindowCandidate& candidate, bool seenBefore)
        {
            int score                 = 0;
            const std::wstring active = window.ActiveTitle();
            if (!active.empty())
            {
                if (candidate.title == active)
                    score += 100;
                else if (candidate.title.starts_with(active))
                    score += 90;
                else if (candidate.title.find(active) != std::wstring::npos)
                    score += 50;
            }
            // Editors can't see their window's place or state, but its title shows the folder.
            if (!window.name.empty())
                return score + (candidate.title.find(window.name) != std::wstring::npos ? 40 : -60) +
                       (seenBefore ? 30 : 0);
            if (window.minimized != candidate.minimized)
                score -= 30;
            else if (!window.minimized && window.width > 0 && candidate.scale > 0)
            {
                const double s         = candidate.scale;
                const double width     = (candidate.frame.right - candidate.frame.left) / s;
                const double height    = (candidate.frame.bottom - candidate.frame.top) / s;
                const double left      = candidate.frame.left / s;
                const double top       = candidate.frame.top / s;
                constexpr double slack = 24; // DIPs: borders, rounding, mixed-DPI placement
                if (std::abs(width - window.width) <= slack && std::abs(height - window.height) <= slack)
                {
                    score += 40;
                    if (std::abs(left - window.left) <= slack && std::abs(top - window.top) <= slack)
                        score += 20;
                }
            }
            if (seenBefore)
                score += 30;
            return score;
        }
    }

    std::map<std::int64_t, HWND> MatchBrowserWindows(const std::vector<BrowserWindow>& windows,
                                                     const std::vector<WindowCandidate>& candidates,
                                                     const std::map<std::int64_t, HWND>& previous)
    {
        std::vector<std::tuple<int, std::size_t, std::size_t>> pairs; // score, window, candidate
        for (std::size_t w = 0; w < windows.size(); ++w)
        {
            const auto before = previous.find(windows[w].id);
            for (std::size_t c = 0; c < candidates.size(); ++c)
            {
                const bool seen = before != previous.end() && before->second == candidates[c].hwnd;
                pairs.emplace_back(Score(windows[w], candidates[c], seen), w, c);
            }
        }
        // Best first; ties go to the earlier window and candidate so the result is stable.
        std::stable_sort(pairs.begin(), pairs.end(),
                         [](const auto& a, const auto& b) { return std::get<0>(a) > std::get<0>(b); });
        const bool onlyOne = windows.size() == 1 && candidates.size() == 1;
        std::map<std::int64_t, HWND> result;
        std::set<std::size_t> usedWindows, usedCandidates;
        for (const auto& [score, w, c] : pairs)
        {
            if (score < kAccept && !(onlyOne && score >= 0))
                break;
            if (usedWindows.count(w) || usedCandidates.count(c))
                continue;
            usedWindows.insert(w);
            usedCandidates.insert(c);
            result[windows[w].id] = candidates[c].hwnd;
        }
        return result;
    }
}
