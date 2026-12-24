// Windows' own text recognition (Windows.Media.Ocr) for "Text on screen" searches: it runs on this
// PC, and needs nothing but a Windows language with text recognition installed. Written against
// the WinRT ABI like GraphicsCapture.cpp, for the same reason.
#include <Windows.h>

#include <roapi.h>
#include <robuffer.h>
#include <windows.foundation.h>
#include <windows.graphics.imaging.h>
#include <windows.media.ocr.h>
#include <windows.storage.streams.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/wrappers/corewrappers.h>

#include <algorithm>

#include "WindowSnapshots.h"

#pragma comment(lib, "runtimeobject.lib")

namespace AltTabPlus::Thumbnails
{
    namespace
    {
        namespace ocr     = ABI::Windows::Media::Ocr;
        namespace imaging = ABI::Windows::Graphics::Imaging;
        namespace streams = ABI::Windows::Storage::Streams;
        using ABI::Windows::Foundation::AsyncStatus;
        using ABI::Windows::Foundation::IAsyncOperation;
        using ABI::Windows::Foundation::IAsyncOperationCompletedHandler;
        using Microsoft::WRL::Callback;
        using Microsoft::WRL::ComPtr;
        using Microsoft::WRL::Wrappers::HString;
        using Microsoft::WRL::Wrappers::HStringReference;

        constexpr DWORD kTimeoutMs = 5000;

        class OcrTextReader final : public ITextReader
        {
        public:
            std::wstring Read(const SnapshotImage& image) override
            {
                if (image.bgra.empty() || !Ready())
                    return {};
                const int most = static_cast<int>(m_maxDimension);
                if (std::max(image.width, image.height) > most)
                    return Recognise(Downscale(image.bgra.data(), image.width, image.height, image.width * 4, most));
                return Recognise(image);
            }

        private:
            bool Ready()
            {
                if (m_tried)
                    return m_engine != nullptr;
                m_tried = true;
                ComPtr<ocr::IOcrEngineStatics> statics;
                if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Media_Ocr_OcrEngine).Get(),
                                                  IID_PPV_ARGS(&statics))) ||
                    FAILED(statics->get_MaxImageDimension(&m_maxDimension)) || m_maxDimension == 0 ||
                    FAILED(RoGetActivationFactory(
                        HStringReference(RuntimeClass_Windows_Graphics_Imaging_SoftwareBitmap).Get(),
                        IID_PPV_ARGS(&m_bitmaps))) ||
                    FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Storage_Streams_Buffer).Get(),
                                                  IID_PPV_ARGS(&m_buffers))))
                    return false;
                // Null when none of the user's languages has text recognition installed.
                statics->TryCreateFromUserProfileLanguages(&m_engine);
                return m_engine != nullptr;
            }

            std::wstring Recognise(const SnapshotImage& image)
            {
                // Grey is all it needs, at a quarter of the memory.
                const UINT32 size = static_cast<UINT32>(image.width) * static_cast<UINT32>(image.height);
                ComPtr<streams::IBuffer> buffer;
                ComPtr<::Windows::Storage::Streams::IBufferByteAccess> access;
                byte* grey = nullptr;
                if (FAILED(m_buffers->Create(size, &buffer)) || FAILED(buffer.As(&access)) ||
                    FAILED(access->Buffer(&grey)) || FAILED(buffer->put_Length(size)))
                    return {};
                const std::uint8_t* pixel = image.bgra.data();
                for (UINT32 i = 0; i < size; ++i, pixel += 4)
                    grey[i] = static_cast<byte>((pixel[0] * 29 + pixel[1] * 150 + pixel[2] * 77) >> 8);

                ComPtr<imaging::ISoftwareBitmap> bitmap;
                if (FAILED(m_bitmaps->CreateCopyFromBuffer(buffer.Get(), imaging::BitmapPixelFormat_Gray8, image.width,
                                                           image.height, &bitmap)))
                    return {};
                ComPtr<IAsyncOperation<ocr::OcrResult*>> operation;
                if (FAILED(m_engine->RecognizeAsync(bitmap.Get(), &operation)))
                    return {};
                // The handler shares the event, so finishing after a timeout is harmless.
                const std::shared_ptr<void> done(CreateEventW(nullptr, TRUE, FALSE, nullptr),
                                                 [](HANDLE event)
                                                 {
                                                     if (event)
                                                         CloseHandle(event);
                                                 });
                if (!done)
                    return {};
                operation->put_Completed(
                    Callback<Microsoft::WRL::Implements<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                        IAsyncOperationCompletedHandler<ocr::OcrResult*>,
                                                        Microsoft::WRL::FtmBase>>(
                        [done](IAsyncOperation<ocr::OcrResult*>*, AsyncStatus) -> HRESULT
                        {
                            SetEvent(done.get());
                            return S_OK;
                        })
                        .Get());
                ComPtr<ocr::IOcrResult> result;
                HString text;
                if (WaitForSingleObject(done.get(), kTimeoutMs) != WAIT_OBJECT_0 ||
                    FAILED(operation->GetResults(&result)) || !result || FAILED(result->get_Text(text.GetAddressOf())))
                    return {};
                UINT32 length      = 0;
                const wchar_t* raw = text.GetRawBuffer(&length);
                return std::wstring(raw, length);
            }

            bool m_tried          = false;
            UINT32 m_maxDimension = 0;
            ComPtr<ocr::IOcrEngine> m_engine;
            ComPtr<imaging::ISoftwareBitmapStatics> m_bitmaps;
            ComPtr<streams::IBufferFactory> m_buffers;
        };
    }

    std::unique_ptr<ITextReader> MakeOcrTextReader()
    {
        return std::make_unique<OcrTextReader>();
    }
}
