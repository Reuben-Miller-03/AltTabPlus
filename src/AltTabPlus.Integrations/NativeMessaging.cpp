#include "NativeMessaging.h"

#include <cstring>
#include <cwctype>
#include <set>

#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::Integrations
{
    std::string FrameNativeMessage(std::string_view json)
    {
        const auto length = static_cast<std::uint32_t>(json.size());
        std::string framed(sizeof(length), '\0');
        std::memcpy(framed.data(), &length, sizeof(length));
        framed.append(json);
        return framed;
    }

    void NativeMessageReader::Append(const char* data, std::size_t size)
    {
        if (m_broken)
            return;
        if (m_offset > 0 && m_offset == m_buffer.size())
        {
            m_buffer.clear();
            m_offset = 0;
        }
        m_buffer.append(data, size);
    }

    std::optional<std::string> NativeMessageReader::Next()
    {
        if (m_broken)
            return std::nullopt;
        std::uint32_t length = 0;
        if (m_buffer.size() - m_offset < sizeof(length))
            return std::nullopt;
        std::memcpy(&length, m_buffer.data() + m_offset, sizeof(length));
        if (length > m_maxSize)
        {
            m_broken = true;
            m_buffer.clear();
            m_offset = 0;
            return std::nullopt;
        }
        if (m_buffer.size() - m_offset - sizeof(length) < length)
            return std::nullopt;
        std::string message = m_buffer.substr(m_offset + sizeof(length), length);
        m_offset += sizeof(length) + length;
        if (m_offset > 64 * 1024 && m_offset * 2 > m_buffer.size())
        {
            m_buffer.erase(0, m_offset);
            m_offset = 0;
        }
        return message;
    }

    BridgeNames MakeBridgeNames(std::wstring_view suffix)
    {
        return {L"\\\\.\\pipe\\AltTabPlus.Tabs." + std::wstring(suffix),
                L"Local\\AltTabPlus.Tabs.Ready." + std::wstring(suffix)};
    }

    BridgeNames DefaultBridgeNames()
    {
        DWORD session = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        return MakeBridgeNames(std::to_wstring(session));
    }

    namespace
    {
        std::wstring Lower(std::wstring text)
        {
            for (auto& c : text)
                c = static_cast<wchar_t>(std::towlower(c));
            return text;
        }
    }

    DWORD FindBrowserProcess(const std::vector<ProcessEntry>& processes, DWORD hostPid, bool topmost)
    {
        auto find = [&](DWORD pid) -> const ProcessEntry*
        {
            for (const auto& entry : processes)
            {
                if (entry.pid == pid)
                    return &entry;
            }
            return nullptr;
        };
        const ProcessEntry* current = find(hostPid);
        std::set<DWORD> seen{hostPid};
        for (int depth = 0; current && depth < 4; ++depth)
        {
            const ProcessEntry* parent = find(current->parent);
            if (!parent || !seen.insert(parent->pid).second)
                return 0;
            const std::wstring exe = Lower(parent->exe);
            if (exe != L"cmd.exe" && exe != L"conhost.exe")
            {
                for (int up = 0; topmost && up < 4; ++up)
                {
                    const ProcessEntry* above = find(parent->parent);
                    if (!above || Lower(above->exe) != exe || !seen.insert(above->pid).second)
                        break;
                    parent = above;
                }
                return parent->pid;
            }
            current = parent;
        }
        return 0;
    }

    std::string JsonQuote(std::string_view utf8)
    {
        std::string out = "\"";
        for (const char c : utf8)
        {
            const auto byte = static_cast<unsigned char>(c);
            if (c == '"' || c == '\\')
            {
                out += '\\';
                out += c;
            }
            else if (byte < 0x20)
            {
                static const char* hex = "0123456789abcdef";
                out += "\\u00";
                out += hex[byte >> 4];
                out += hex[byte & 0xF];
            }
            else
            {
                out += c;
            }
        }
        out += '"';
        return out;
    }

    std::string HostHelloMessage(DWORD browserPid, std::wstring_view browserExe, std::wstring_view origin, bool editor)
    {
        return "{\"type\":\"hello\",\"browserPid\":" + std::to_string(browserPid) +
               ",\"browserExe\":" + JsonQuote(Common::ToUtf8(browserExe)) +
               ",\"origin\":" + JsonQuote(Common::ToUtf8(origin)) + (editor ? ",\"editor\":true}" : "}");
    }
}
