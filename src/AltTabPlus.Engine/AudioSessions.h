#pragma once

#include <Windows.h>

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "AltTabPlus.Common/MessageThread.h"
#include "AltTabPlus.WindowModel/WindowInfo.h"

namespace AltTabPlus::Engine
{
    // One app's sound on one device, as Windows' volume mixer lists it.
    struct AudioSession
    {
        DWORD processId = 0;
        std::wstring exePath;
        bool playing                               = false; // a stream is running now
        bool muted                                 = false;
        bool operator==(const AudioSession&) const = default;
    };

    enum class Sound : std::uint8_t
    {
        None,
        Playing,
        Muted, // the app is muted, playing or not
    };

    // The sessions that belong to a window: those of its own process if there are any, else those of
    // its app (browsers and many others play sound from a helper process), unless the session's
    // process has a window of its own in `windows`. Pure.
    std::vector<AudioSession> SessionsOf(const WindowModel::WindowInfo& window,
                                         std::span<const WindowModel::WindowInfo> windows,
                                         std::span<const AudioSession> sessions);
    Sound SoundOf(std::span<const AudioSession> sessions) noexcept;

    // Reads and mutes other apps' sound through Core Audio, on its own "Audio" thread (the audio
    // service can take a while to answer). Read when the switcher opens; nothing runs in between.
    class AudioService
    {
    public:
        using ReadCallback = std::function<void(std::vector<AudioSession>)>; // on the "Audio" thread

        ~AudioService();
        bool Start(ReadCallback onRead);
        void Stop();
        void Read();
        // Mutes or unmutes every session of these processes, then reads again.
        void SetMuted(std::vector<DWORD> processes, bool muted);

    private:
        ReadCallback m_onRead;
        Common::MessageThread m_thread{"Audio"};
    };
}
