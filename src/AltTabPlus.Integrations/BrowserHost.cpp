#include "BrowserHost.h"

#include <Windows.h>

#include <cwctype>

#include "AltTabPlus.Common/Hash.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Settings/Json.h"
#include "NativeMessaging.h"

#pragma comment(lib, "advapi32.lib")

namespace AltTabPlus::Integrations
{
    namespace
    {
        constexpr wchar_t kChromiumManifest[] = L"com.alttabplus.tabs.chromium.json";
        constexpr wchar_t kFirefoxManifest[]  = L"com.alttabplus.tabs.firefox.json";

        std::filesystem::path ManifestPath(const std::filesystem::path& folder, bool firefox)
        {
            return folder / (firefox ? kFirefoxManifest : kChromiumManifest);
        }

        std::wstring ReadDefaultValue(const std::wstring& key)
        {
            wchar_t value[MAX_PATH * 2]{};
            DWORD size = sizeof(value);
            if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, value, &size) !=
                ERROR_SUCCESS)
                return {};
            return value;
        }

        bool SamePath(const std::wstring& a, const std::filesystem::path& b)
        {
            std::error_code error;
            if (a.empty())
                return false;
            return std::filesystem::equivalent(a, b, error) ||
                   std::filesystem::path(a).lexically_normal() == b.lexically_normal();
        }
    }

    std::string ChromiumExtensionIdFromKey(const std::vector<std::uint8_t>& publicKey)
    {
        const std::string hex = Common::Sha256Hex(publicKey);
        std::string id;
        for (std::size_t i = 0; i < 32 && i < hex.size(); ++i)
        {
            const char c     = hex[i];
            const int nibble = c >= '0' && c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
            id += static_cast<char>('a' + nibble);
        }
        return id;
    }

    std::string ChromiumHostManifest(const std::filesystem::path& hostExe)
    {
        Settings::Json manifest = {
            {"name", Common::ToUtf8(kNativeHostName)},
            {"description", "AltTab+ tab list"},
            {"path", Common::ToUtf8(hostExe.wstring())},
            {"type", "stdio"},
            {"allowed_origins", {std::string("chrome-extension://") + kChromiumExtensionId + "/"}},
        };
        for (const char* id : kStoreExtensionIds)
            manifest["allowed_origins"].push_back(std::string("chrome-extension://") + id + "/");
        return Settings::DumpJson(manifest);
    }

    std::string FirefoxHostManifest(const std::filesystem::path& hostExe)
    {
        Settings::Json manifest = {
            {"name", Common::ToUtf8(kNativeHostName)},     {"description", "AltTab+ tab list"},
            {"path", Common::ToUtf8(hostExe.wstring())},   {"type", "stdio"},
            {"allowed_extensions", {kFirefoxExtensionId}},
        };
        return Settings::DumpJson(manifest);
    }

    std::vector<RegistryEntry> BrowserHostRegistryKeys()
    {
        const std::wstring name = kNativeHostName;
        return {
            {L"Software\\Microsoft\\Edge\\NativeMessagingHosts\\" + name, false},
            {L"Software\\Google\\Chrome\\NativeMessagingHosts\\" + name, false},
            {L"Software\\Chromium\\NativeMessagingHosts\\" + name, false},
            {L"Software\\Mozilla\\NativeMessagingHosts\\" + name, true},
        };
    }

    bool RegisterBrowserHost(const std::filesystem::path& folder, const std::filesystem::path& hostExe,
                             std::string* error)
    {
        auto fail = [&](std::string why)
        {
            if (error)
                *error = std::move(why);
            return false;
        };
        if (hostExe.empty() || !std::filesystem::exists(hostExe))
            return fail("AltTabPlus.TabHost.exe isn't next to the app");
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        std::string writeError;
        if (!Settings::WriteTextFileAtomic(ManifestPath(folder, false), ChromiumHostManifest(hostExe), &writeError) ||
            !Settings::WriteTextFileAtomic(ManifestPath(folder, true), FirefoxHostManifest(hostExe), &writeError))
            return fail("couldn't write the host manifest: " + writeError);
        for (const auto& entry : BrowserHostRegistryKeys())
        {
            const std::wstring value = ManifestPath(folder, entry.firefox).wstring();
            if (ReadDefaultValue(entry.key) == value)
                continue;
            const LSTATUS status = RegSetKeyValueW(HKEY_CURRENT_USER, entry.key.c_str(), nullptr, REG_SZ, value.c_str(),
                                                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
            if (status != ERROR_SUCCESS)
                return fail("couldn't write HKCU\\" + Common::ToUtf8(entry.key) + " (" + std::to_string(status) + ")");
        }
        return true;
    }

    void UnregisterBrowserHost(const std::filesystem::path& folder)
    {
        for (const auto& entry : BrowserHostRegistryKeys())
        {
            if (SamePath(ReadDefaultValue(entry.key), ManifestPath(folder, entry.firefox)))
                RegDeleteKeyW(HKEY_CURRENT_USER, entry.key.c_str());
        }
        std::error_code ec;
        std::filesystem::remove(ManifestPath(folder, false), ec);
        std::filesystem::remove(ManifestPath(folder, true), ec);
        if (std::filesystem::is_empty(folder, ec))
            std::filesystem::remove(folder, ec);
    }

    bool IsBrowserHostRegistered(const std::filesystem::path& folder)
    {
        for (const auto& entry : BrowserHostRegistryKeys())
        {
            if (!SamePath(ReadDefaultValue(entry.key), ManifestPath(folder, entry.firefox)))
                return false;
        }
        return std::filesystem::exists(ManifestPath(folder, false));
    }

    std::filesystem::path FindHostExe()
    {
        wchar_t path[MAX_PATH * 2]{};
        const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (length == 0 || length >= std::size(path))
            return {};
        const auto host = std::filesystem::path(path).parent_path() / kNativeHostExe;
        std::error_code error;
        return std::filesystem::exists(host, error) ? host : std::filesystem::path{};
    }
}
