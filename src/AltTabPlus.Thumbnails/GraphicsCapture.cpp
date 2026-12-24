// Windows.Graphics.Capture for last-frame pictures (WindowSnapshots.h). Documented APIs only:
// IGraphicsCaptureItemInterop::CreateForWindow, Direct3D11CaptureFramePool, GraphicsCaptureSession.
// Written against the WinRT ABI with WRL rather than C++/WinRT: this library links into the UI,
// whose C++/WinRT version comes from NuGet, and two projection versions can't share a binary.
#include <Windows.h>

#include <d3d11.h>
#include <dxgi.h>
#include <roapi.h>
#include <windows.foundation.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <windows.security.authorization.appcapabilityaccess.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/wrappers/corewrappers.h>

#include <algorithm>
#include <cstring>

#include "WindowSnapshots.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "runtimeobject.lib")

namespace AltTabPlus::Thumbnails
{
    namespace
    {
        namespace wgc = ABI::Windows::Graphics::Capture;
        using ABI::Windows::Foundation::IClosable;
        using ABI::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;
        using ABI::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface;
        using ABI::Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus;
        using Microsoft::WRL::Callback;
        using Microsoft::WRL::ComPtr;
        using Microsoft::WRL::Wrappers::HStringReference;

        constexpr DWORD kFrameTimeoutMs  = 250;
        constexpr DWORD kAccessTimeoutMs = 2000;

        template <typename T> void Close(const ComPtr<T>& object)
        {
            ComPtr<IClosable> closable;
            if (object && SUCCEEDED(object.As(&closable)))
                closable->Close();
        }

        class GraphicsCaptureSnapshotter final : public ISnapshotCapturer
        {
        public:
            ~GraphicsCaptureSnapshotter() override
            {
                if (m_arrived)
                    CloseHandle(m_arrived);
            }

            std::shared_ptr<const SnapshotImage> Capture(HWND window, int maxEdge, SnapshotImage* full) override
            {
                // Windows doesn't draw minimised windows: no frame would come.
                if (!window || !IsWindow(window) || IsIconic(window) || !Ready())
                    return nullptr;
                // An app that asked not to be captured (a password manager, a protected video)
                // keeps its icon rather than showing a black picture.
                DWORD affinity = WDA_NONE;
                if (GetWindowDisplayAffinity(window, &affinity) && affinity != WDA_NONE)
                    return nullptr;

                ComPtr<wgc::IGraphicsCaptureItem> item;
                if (FAILED(m_itemInterop->CreateForWindow(window, IID_PPV_ARGS(&item))) || !item)
                    return nullptr;
                ABI::Windows::Graphics::SizeInt32 size{};
                if (FAILED(item->get_Size(&size)) || size.Width <= 0 || size.Height <= 0)
                    return nullptr;

                // One buffer, free-threaded: FrameArrived fires on a system thread, which only
                // signals the event this thread waits on.
                ComPtr<wgc::IDirect3D11CaptureFramePool> pool;
                if (FAILED(m_poolStatics->CreateFreeThreaded(
                        m_device.Get(), ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized, 1,
                        size, &pool)))
                    return nullptr;
                ComPtr<wgc::IGraphicsCaptureSession> session;
                if (FAILED(pool->CreateCaptureSession(item.Get(), &session)))
                {
                    Close(pool);
                    return nullptr;
                }
                ComPtr<wgc::IGraphicsCaptureSession2> session2;
                if (SUCCEEDED(session.As(&session2)))
                    session2->put_IsCursorCaptureEnabled(false);
                ComPtr<wgc::IGraphicsCaptureSession3> session3;
                if (m_borderless && SUCCEEDED(session.As(&session3)))
                    session3->put_IsBorderRequired(false);

                ResetEvent(m_arrived);
                const HANDLE arrived = m_arrived;
                EventRegistrationToken token{};
                // Agile (FtmBase): the free-threaded pool calls it straight from its own thread.
                pool->add_FrameArrived(
                    Callback<Microsoft::WRL::Implements<
                        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                        ABI::Windows::Foundation::ITypedEventHandler<wgc::Direct3D11CaptureFramePool*, IInspectable*>,
                        Microsoft::WRL::FtmBase>>(
                        [arrived](wgc::IDirect3D11CaptureFramePool*, IInspectable*) -> HRESULT
                        {
                            SetEvent(arrived);
                            return S_OK;
                        })
                        .Get(),
                    &token);

                std::shared_ptr<const SnapshotImage> result;
                if (SUCCEEDED(session->StartCapture()) &&
                    WaitForSingleObject(arrived, kFrameTimeoutMs) == WAIT_OBJECT_0)
                {
                    ComPtr<wgc::IDirect3D11CaptureFrame> frame;
                    if (SUCCEEDED(pool->TryGetNextFrame(&frame)) && frame)
                    {
                        result = Read(frame.Get(), maxEdge, full);
                        Close(frame);
                    }
                }
                pool->remove_FrameArrived(token);
                Close(session);
                Close(pool);
                return result;
            }

        private:
            // Device, factories and feature checks, once, on the capture thread.
            bool Ready()
            {
                if (m_tried)
                    return m_device != nullptr;
                m_tried = true;

                ComPtr<wgc::IGraphicsCaptureSessionStatics> sessionStatics;
                boolean supported = false;
                if (FAILED(RoGetActivationFactory(
                        HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession).Get(),
                        IID_PPV_ARGS(&sessionStatics))) ||
                    FAILED(sessionStatics->IsSupported(&supported)) || !supported)
                    return false;
                if (FAILED(RoGetActivationFactory(
                        HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem).Get(),
                        IID_PPV_ARGS(&m_itemInterop))) ||
                    FAILED(RoGetActivationFactory(
                        HStringReference(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool).Get(),
                        IID_PPV_ARGS(&m_poolStatics))))
                    return false;

                if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                             D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &m_d3d,
                                             nullptr, &m_context)) &&
                    FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                             nullptr, 0, D3D11_SDK_VERSION, &m_d3d, nullptr, &m_context)))
                    return false;
                ComPtr<IDXGIDevice> dxgi;
                ComPtr<IInspectable> inspectable;
                if (FAILED(m_d3d.As(&dxgi)) || FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), &inspectable)) ||
                    FAILED(inspectable.As(&m_device)))
                {
                    m_device = nullptr;
                    return false;
                }
                m_arrived = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                if (!m_arrived)
                {
                    m_device = nullptr;
                    return false;
                }
                m_borderless = AskForBorderless();
                return true;
            }

            // Turning the yellow capture border off needs the user's consent for packaged apps;
            // an unpackaged app is allowed without a prompt. Anything else keeps the border.
            static bool AskForBorderless()
            {
                ComPtr<wgc::IGraphicsCaptureAccessStatics> access;
                if (FAILED(RoGetActivationFactory(
                        HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureAccess).Get(),
                        IID_PPV_ARGS(&access))))
                    return false; // older than Windows 10 20348: the border can't be turned off
                ComPtr<ABI::Windows::Foundation::IAsyncOperation<AppCapabilityAccessStatus>> operation;
                if (FAILED(access->RequestAccessAsync(wgc::GraphicsCaptureAccessKind_Borderless, &operation)))
                    return false;
                // The handler shares the event, so a late completion after a timeout is harmless.
                const std::shared_ptr<void> done(CreateEventW(nullptr, TRUE, FALSE, nullptr),
                                                 [](HANDLE event) { CloseHandle(event); });
                if (!done.get())
                    return false;
                operation->put_Completed(
                    Callback<Microsoft::WRL::Implements<
                        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                        ABI::Windows::Foundation::IAsyncOperationCompletedHandler<AppCapabilityAccessStatus>,
                        Microsoft::WRL::FtmBase>>(
                        [done](ABI::Windows::Foundation::IAsyncOperation<AppCapabilityAccessStatus>*,
                               ABI::Windows::Foundation::AsyncStatus) -> HRESULT
                        {
                            SetEvent(done.get());
                            return S_OK;
                        })
                        .Get());
                AppCapabilityAccessStatus status = ABI::Windows::Security::Authorization::AppCapabilityAccess::
                    AppCapabilityAccessStatus_DeniedBySystem;
                const bool finished = WaitForSingleObject(done.get(), kAccessTimeoutMs) == WAIT_OBJECT_0;
                if (!finished || FAILED(operation->GetResults(&status)))
                    return false;
                return status ==
                       ABI::Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus_Allowed;
            }

            std::shared_ptr<const SnapshotImage> Read(wgc::IDirect3D11CaptureFrame* frame, int maxEdge,
                                                      SnapshotImage* full)
            {
                ComPtr<IDirect3DSurface> surface;
                ComPtr<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
                ComPtr<ID3D11Texture2D> texture;
                if (FAILED(frame->get_Surface(&surface)) || FAILED(surface.As(&access)) ||
                    FAILED(access->GetInterface(IID_PPV_ARGS(&texture))))
                    return nullptr;
                D3D11_TEXTURE2D_DESC desc{};
                texture->GetDesc(&desc);
                // The window may have shrunk since the pool was made: only the content is valid.
                ABI::Windows::Graphics::SizeInt32 content{};
                frame->get_ContentSize(&content);
                const int width  = std::min<int>(content.Width, static_cast<int>(desc.Width));
                const int height = std::min<int>(content.Height, static_cast<int>(desc.Height));
                if (width <= 0 || height <= 0)
                    return nullptr;

                desc.Usage          = D3D11_USAGE_STAGING;
                desc.BindFlags      = 0;
                desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                desc.MiscFlags      = 0;
                ComPtr<ID3D11Texture2D> staging;
                if (FAILED(m_d3d->CreateTexture2D(&desc, nullptr, &staging)))
                    return nullptr;
                m_context->CopyResource(staging.Get(), texture.Get());
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (FAILED(m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
                    return nullptr;
                auto image =
                    std::make_shared<SnapshotImage>(Downscale(static_cast<const std::uint8_t*>(mapped.pData), width,
                                                              height, static_cast<int>(mapped.RowPitch), maxEdge));
                if (full)
                {
                    full->width = full->sourceWidth = width;
                    full->height = full->sourceHeight = height;
                    const std::size_t row             = static_cast<std::size_t>(width) * 4;
                    full->bgra.resize(row * height);
                    for (int y = 0; y < height; ++y)
                        std::memcpy(full->bgra.data() + y * row,
                                    static_cast<const std::uint8_t*>(mapped.pData) +
                                        static_cast<std::size_t>(y) * mapped.RowPitch,
                                    row);
                }
                m_context->Unmap(staging.Get(), 0);
                if (image->bgra.empty())
                    return nullptr;
                MakeOpaqueIfAlphaIsMissing(*image);
                return image;
            }

            bool m_tried      = false;
            bool m_borderless = false;
            HANDLE m_arrived  = nullptr;
            ComPtr<IGraphicsCaptureItemInterop> m_itemInterop;
            ComPtr<wgc::IDirect3D11CaptureFramePoolStatics2> m_poolStatics;
            ComPtr<ID3D11Device> m_d3d;
            ComPtr<ID3D11DeviceContext> m_context;
            ComPtr<IDirect3DDevice> m_device;
        };
    }

    std::unique_ptr<ISnapshotCapturer> MakeGraphicsCaptureSnapshotter()
    {
        return std::make_unique<GraphicsCaptureSnapshotter>();
    }
}
