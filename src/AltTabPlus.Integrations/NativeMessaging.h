#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::Integrations
{
    // Browser native messaging (the extension provider): each message is
    // UTF-8 JSON preceded by its length as a 32-bit integer in native byte order. The browser
    // accepts at most 1 MB from a host; hosts get up to 4 GB, so we cap what we accept.
    inline constexpr std::size_t kMaxMessageToBrowser   = 1024 * 1024;
    inline constexpr std::size_t kMaxMessageFromBrowser = 16 * 1024 * 1024;

    // The host's name, registered for every browser (lower case, dots: the browsers' rule).
    inline constexpr wchar_t kNativeHostName[] = L"com.alttabplus.tabs";
    // The host exe, next to AltTabPlus_UI.exe.
    inline constexpr wchar_t kNativeHostExe[] = L"AltTabPlus.TabHost.exe";

    // The length prefix and the message.
    std::string FrameNativeMessage(std::string_view json);

    // Splits a byte stream (the host's stdin) into messages. Pure.
    class NativeMessageReader
    {
    public:
        explicit NativeMessageReader(std::size_t maxSize = kMaxMessageFromBrowser) : m_maxSize(maxSize) {}
        void Append(const char* data, std::size_t size);
        // The next whole message, or nothing until more bytes arrive.
        std::optional<std::string> Next();
        // A message claimed to be bigger than the cap: the stream can't be trusted any more.
        bool Broken() const noexcept { return m_broken; }

    private:
        std::size_t m_maxSize;
        std::string m_buffer;
        std::size_t m_offset = 0;
        bool m_broken        = false;
    };

    // How the host and the app find each other in this logon session: the app's message pipe,
    // and a manual-reset event the app sets while the pipe is listening (the host waits on it
    // instead of polling). `suffix` is the session id; tests pass their own.
    struct BridgeNames
    {
        std::wstring pipe;  // \\.\pipe\AltTabPlus.Tabs.<suffix>
        std::wstring ready; // Local\AltTabPlus.Tabs.Ready.<suffix>
    };
    BridgeNames MakeBridgeNames(std::wstring_view suffix);
    BridgeNames DefaultBridgeNames(); // this process's session

    // A process and its parent, for finding the browser that started the host.
    struct ProcessEntry
    {
        DWORD pid    = 0;
        DWORD parent = 0;
        std::wstring exe; // file name, any case
    };
    // The browser that started the host: walks up from the host's parent, skipping the shells
    // Chromium starts hosts through (cmd.exe, conhost.exe). 0 if not found. An editor's extension
    // runs in a helper process: with `topmost`, the walk goes on up while the parent is the same
    // exe, to the process that owns the windows. Pure.
    DWORD FindBrowserProcess(const std::vector<ProcessEntry>& processes, DWORD hostPid, bool topmost = false);

    // The host's first message to the app: which browser it speaks for.
    std::string HostHelloMessage(DWORD browserPid, std::wstring_view browserExe, std::wstring_view origin,
                                 bool editor = false);

    // JSON string literal (quotes included) of UTF-8 text.
    std::string JsonQuote(std::string_view utf8);
}
