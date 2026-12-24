#include "AudioSessions.h"

#include <objbase.h>

#include <audioclient.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>

#include "AltTabPlus.Common/Log.h"

#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::Engine
{
    using Microsoft::WRL::ComPtr;

    namespace
    {
        std::wstring ExePath(DWORD processId)
        {
            std::wstring result;
            if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId))
            {
                wchar_t path[MAX_PATH * 4];
                DWORD size = static_cast<DWORD>(std::size(path));
                if (QueryFullProcessImageNameW(process, 0, path, &size))
                    result.assign(path, size);
                CloseHandle(process);
            }
            return result;
        }

        // Every app session on every speaker or headphone in use.
        template <class F> void ForEachSession(F&& visit)
        {
            ComPtr<IMMDeviceEnumerator> devices;
            ComPtr<IMMDeviceCollection> outputs;
            UINT outputCount = 0;
            if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) ||
                FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &outputs)) ||
                FAILED(outputs->GetCount(&outputCount)))
                return; // no sound hardware, or the audio service isn't running
            for (UINT i = 0; i < outputCount; ++i)
            {
                ComPtr<IMMDevice> device;
                ComPtr<IAudioSessionManager2> manager;
                ComPtr<IAudioSessionEnumerator> list;
                int count = 0;
                if (FAILED(outputs->Item(i, &device)) ||
                    FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                            reinterpret_cast<void**>(manager.GetAddressOf()))) ||
                    FAILED(manager->GetSessionEnumerator(&list)) || FAILED(list->GetCount(&count)))
                    continue;
                for (int s = 0; s < count; ++s)
                {
                    ComPtr<IAudioSessionControl> control;
                    ComPtr<IAudioSessionControl2> session;
                    ComPtr<ISimpleAudioVolume> volume;
                    DWORD processId = 0;
                    if (FAILED(list->GetSession(s, &control)) || FAILED(control.As(&session)) ||
                        FAILED(control.As(&volume)) || session->IsSystemSoundsSession() == S_OK ||
                        FAILED(session->GetProcessId(&processId)) || processId == 0)
                        continue;
                    visit(processId, *session.Get(), *volume.Get());
                }
            }
        }

        std::vector<AudioSession> ReadSessions()
        {
            std::vector<AudioSession> sessions;
            ForEachSession(
                [&](DWORD processId, IAudioSessionControl2& session, ISimpleAudioVolume& volume)
                {
                    AudioSessionState state = AudioSessionStateInactive;
                    BOOL muted              = FALSE;
                    if (FAILED(session.GetState(&state)) || state == AudioSessionStateExpired ||
                        FAILED(volume.GetMute(&muted)))
                        return;
                    if (state != AudioSessionStateActive && !muted)
                        return; // silent: nothing to say about it
                    sessions.push_back(
                        {processId, ExePath(processId), state == AudioSessionStateActive, muted != FALSE});
                });
            return sessions;
        }
    }

    std::vector<AudioSession> SessionsOf(const WindowModel::WindowInfo& window,
                                         std::span<const WindowModel::WindowInfo> windows,
                                         std::span<const AudioSession> sessions)
    {
        std::vector<AudioSession> own;
        std::vector<AudioSession> app;
        for (const auto& session : sessions)
        {
            if (session.processId == window.processId)
                own.push_back(session);
            else if (!session.exePath.empty() && !window.exePath.empty() &&
                     CompareStringOrdinal(session.exePath.c_str(), -1, window.exePath.c_str(), -1, TRUE) ==
                         CSTR_EQUAL &&
                     std::none_of(windows.begin(), windows.end(),
                                  [&](const auto& other) { return other.processId == session.processId; }))
                app.push_back(session);
        }
        return own.empty() ? app : own;
    }

    Sound SoundOf(std::span<const AudioSession> sessions) noexcept
    {
        Sound sound = Sound::None;
        for (const auto& session : sessions)
        {
            if (session.playing && !session.muted)
                return Sound::Playing;
            if (session.muted)
                sound = Sound::Muted;
        }
        return sound;
    }

    AudioService::~AudioService()
    {
        Stop();
    }

    bool AudioService::Start(ReadCallback onRead)
    {
        if (m_thread.IsRunning())
            return true;
        m_onRead = std::move(onRead);
        return m_thread.Start({.onStart = [] { return SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)); },
                               .onStop  = [] { CoUninitialize(); }});
    }

    void AudioService::Stop()
    {
        m_thread.Stop();
    }

    void AudioService::Read()
    {
        m_thread.Post([this] { m_onRead(ReadSessions()); });
    }

    void AudioService::SetMuted(std::vector<DWORD> processes, bool muted)
    {
        m_thread.Post(
            [this, processes = std::move(processes), muted]
            {
                ForEachSession(
                    [&](DWORD processId, IAudioSessionControl2&, ISimpleAudioVolume& volume)
                    {
                        if (std::find(processes.begin(), processes.end(), processId) == processes.end())
                            return;
                        if (const HRESULT result = volume.SetMute(muted, nullptr); FAILED(result))
                            ATP_LOG_WARN("Couldn't change an app's sound (0x{:08X})", static_cast<unsigned>(result));
                    });
                m_onRead(ReadSessions());
            });
    }
}
