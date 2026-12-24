#pragma once

#include "AltTabPlus.Customization/Background.h"

namespace AltTabPlus::Engine
{
    // Reads background media with documented Windows APIs: the file's first bytes (type by
    // content), WIC for pictures (size, frame count, first frame), and the shell for videos (frame
    // size from the property system, the first frame from the thumbnail cache). Initialises COM
    // on the calling thread if it isn't already. Only reads files; never blocks on other apps.
    class Win32MediaProbe final : public Customization::IMediaProbe
    {
    public:
        std::optional<Customization::MediaInfo> Probe(const std::filesystem::path& file) override;
        std::optional<Customization::Bitmap> Still(const std::filesystem::path& file, int maxEdge) override;
    };

    // Battery saver is on (GetSystemPowerStatus); backgrounds then show their still.
    bool BatterySaverOn() noexcept;
    // This is a Remote Desktop session (GetSystemMetrics(SM_REMOTESESSION)).
    bool RemoteSession() noexcept;
}
