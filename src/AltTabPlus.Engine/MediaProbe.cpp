#include <Windows.h>

#include <ShObjIdl_core.h>
#include <propkey.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "MediaProbe.h"

#include <array>
#include <fstream>
#include <system_error>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::Engine
{
    using Microsoft::WRL::ComPtr;
    namespace Customization = ::AltTabPlus::Customization;

    namespace
    {
        // COM for this call; balanced only if this call started it.
        struct ComScope
        {
            bool initialized                     = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            ComScope()                           = default;
            ComScope(const ComScope&)            = delete;
            ComScope& operator=(const ComScope&) = delete;
            ~ComScope()
            {
                if (initialized)
                    CoUninitialize();
            }
        };

        ComPtr<IWICImagingFactory> Factory()
        {
            ComPtr<IWICImagingFactory> factory;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
            return factory;
        }

        std::optional<Customization::Bitmap> FromWicSource(IWICImagingFactory* factory, IWICBitmapSource* source,
                                                           int maxEdge)
        {
            UINT width = 0, height = 0;
            if (FAILED(source->GetSize(&width, &height)) || width == 0 || height == 0)
                return std::nullopt;
            ComPtr<IWICBitmapSource> current = source;
            if (maxEdge > 0 && (width > static_cast<UINT>(maxEdge) || height > static_cast<UINT>(maxEdge)))
            {
                const double factor = static_cast<double>(maxEdge) / std::max(width, height);
                const UINT w        = std::max<UINT>(1, static_cast<UINT>(width * factor + 0.5));
                const UINT h        = std::max<UINT>(1, static_cast<UINT>(height * factor + 0.5));
                ComPtr<IWICBitmapScaler> scaler;
                if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
                    FAILED(scaler->Initialize(current.Get(), w, h, WICBitmapInterpolationModeFant)))
                    return std::nullopt;
                current = scaler;
                width   = w;
                height  = h;
            }
            ComPtr<IWICBitmapSource> converted;
            if (FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, current.Get(), &converted)))
                return std::nullopt;
            Customization::Bitmap bitmap;
            bitmap.width  = static_cast<int>(width);
            bitmap.height = static_cast<int>(height);
            bitmap.pixels.resize(static_cast<std::size_t>(width) * height);
            // 32bpp BGRA in memory is 0xAARRGGBB as a little-endian uint32.
            if (FAILED(converted->CopyPixels(nullptr, width * 4, static_cast<UINT>(bitmap.pixels.size() * 4),
                                             reinterpret_cast<BYTE*>(bitmap.pixels.data()))))
                return std::nullopt;
            return bitmap;
        }

        std::optional<Customization::Bitmap> FromHBitmap(HBITMAP handle)
        {
            BITMAP info{};
            if (!GetObjectW(handle, sizeof(info), &info) || info.bmWidth <= 0 || info.bmHeight == 0)
                return std::nullopt;
            Customization::Bitmap bitmap;
            bitmap.width  = info.bmWidth;
            bitmap.height = std::abs(info.bmHeight);
            bitmap.pixels.resize(static_cast<std::size_t>(bitmap.width) * bitmap.height);
            BITMAPINFO header{};
            header.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
            header.bmiHeader.biWidth       = bitmap.width;
            header.bmiHeader.biHeight      = -bitmap.height; // top-down
            header.bmiHeader.biPlanes      = 1;
            header.bmiHeader.biBitCount    = 32;
            header.bmiHeader.biCompression = BI_RGB;
            HDC dc                         = GetDC(nullptr);
            const int rows = GetDIBits(dc, handle, 0, static_cast<UINT>(bitmap.height), bitmap.pixels.data(), &header,
                                       DIB_RGB_COLORS);
            ReleaseDC(nullptr, dc);
            if (rows != bitmap.height)
                return std::nullopt;
            // Video thumbnails have no alpha; an all-zero channel means opaque.
            bool anyAlpha = false;
            for (const auto p : bitmap.pixels)
                anyAlpha |= (p >> 24) != 0;
            if (!anyAlpha)
            {
                for (auto& p : bitmap.pixels)
                    p |= 0xFF000000u;
            }
            return bitmap;
        }
    }

    std::optional<Customization::MediaInfo> Win32MediaProbe::Probe(const std::filesystem::path& file)
    {
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error))
            return std::nullopt;
        Customization::MediaInfo info;
        info.fileSize = std::filesystem::file_size(file, error);
        if (error)
            return std::nullopt;
        std::array<std::uint8_t, 32> header{};
        {
            std::ifstream stream(file, std::ios::binary);
            stream.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
            if (stream.gcount() < 4)
                return info; // Unknown type; CheckMedia says so
            info.type = Customization::SniffMedia(
                std::span<const std::uint8_t>(header.data(), static_cast<std::size_t>(stream.gcount())));
        }
        if (info.type == Customization::MediaType::Unknown || info.fileSize > Customization::kMaxMediaFileBytes)
            return info;

        ComScope com;
        if (Customization::IsVideoType(info.type))
        {
            ComPtr<IShellItem2> item;
            if (SUCCEEDED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&item))))
            {
                ULONG width = 0, height = 0;
                if (SUCCEEDED(item->GetUInt32(PKEY_Video_FrameWidth, &width)) &&
                    SUCCEEDED(item->GetUInt32(PKEY_Video_FrameHeight, &height)))
                {
                    info.width  = static_cast<int>(width);
                    info.height = static_cast<int>(height);
                }
            }
            return info;
        }
        auto factory = Factory();
        ComPtr<IWICBitmapDecoder> decoder;
        if (!factory || FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                                                  WICDecodeMetadataCacheOnDemand, &decoder)))
            return info; // width 0: "couldn't be decoded"
        UINT frames = 1;
        decoder->GetFrameCount(&frames);
        info.frames = static_cast<int>(std::max<UINT>(1, frames));
        if (info.type == Customization::MediaType::Ico)
            info.frames = 1; // icon "frames" are sizes, not animation
        ComPtr<IWICBitmapFrameDecode> frame;
        if (SUCCEEDED(decoder->GetFrame(0, &frame)))
        {
            UINT width = 0, height = 0;
            frame->GetSize(&width, &height);
            info.width  = static_cast<int>(width);
            info.height = static_cast<int>(height);
        }
        return info;
    }

    std::optional<Customization::Bitmap> Win32MediaProbe::Still(const std::filesystem::path& file, int maxEdge)
    {
        ComScope com;
        std::array<std::uint8_t, 16> header{};
        {
            std::ifstream stream(file, std::ios::binary);
            stream.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
            if (stream.gcount() < 4)
                return std::nullopt;
        }
        if (Customization::IsVideoType(Customization::SniffMedia(header)))
        {
            // The thumbnail cache's frame (the shell's video thumbnailer), never an icon.
            ComPtr<IShellItemImageFactory> images;
            if (FAILED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&images))))
                return std::nullopt;
            HBITMAP bitmap = nullptr;
            const int edge = std::clamp(maxEdge, 16, 1024); // the cache's largest size
            if (FAILED(images->GetImage(SIZE{edge, edge}, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &bitmap)) ||
                !bitmap)
                return std::nullopt;
            auto result = FromHBitmap(bitmap);
            DeleteObject(bitmap);
            return result;
        }
        auto factory = Factory();
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (!factory ||
            FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                                      WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)))
            return std::nullopt;
        return FromWicSource(factory.Get(), frame.Get(), maxEdge);
    }

    bool BatterySaverOn() noexcept
    {
        SYSTEM_POWER_STATUS status{};
        return GetSystemPowerStatus(&status) && status.SystemStatusFlag == 1;
    }

    bool RemoteSession() noexcept
    {
        return GetSystemMetrics(SM_REMOTESESSION) != 0;
    }
}
