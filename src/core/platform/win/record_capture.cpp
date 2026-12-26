#include "record_capture.h"

#include "record_media.h"

#include <QRect>

#include <cstring>
#include <cwchar>

#include <windows.h>
#include <d3d11.h>
#include <roapi.h>
#include <winstring.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <windows.foundation.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <wrl/client.h>

namespace Zalos::Core::Platform::Record {

namespace {

using Microsoft::WRL::ComPtr;
namespace Capture = ABI::Windows::Graphics::Capture;
namespace Direct3D = ABI::Windows::Graphics::DirectX::Direct3D11;
using ABI::Windows::Graphics::SizeInt32;
using Access = ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;

constexpr auto kPixels = ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized;
constexpr int kBuffers = 2;

template <typename T>
ComPtr<T> factory(const wchar_t* name) {
    HSTRING_HEADER header;
    HSTRING text = nullptr;
    ComPtr<T> result;
    if (SUCCEEDED(WindowsCreateStringReference(name, static_cast<UINT32>(std::wcslen(name)), &header, &text))) {
        RoGetActivationFactory(text, __uuidof(T), reinterpret_cast<void**>(result.ReleaseAndGetAddressOf()));
    }
    return result;
}

class CaptureScreen : public Screen {
public:
    ~CaptureScreen() override {
        ComPtr<ABI::Windows::Foundation::IClosable> closable;
        if (m_session && SUCCEEDED(m_session.As(&closable))) closable->Close();
        if (m_pool && SUCCEEDED(m_pool.As(&closable))) closable->Close();
    }

    bool open(const QCborMap& request) {
        m_window = reinterpret_cast<HWND>(static_cast<quintptr>(request[QStringLiteral("window")].toInteger()));
        const auto monitor =
            reinterpret_cast<HMONITOR>(static_cast<quintptr>(request[QStringLiteral("monitor")].toInteger()));
        const auto interop = factory<IGraphicsCaptureItemInterop>(L"Windows.Graphics.Capture.GraphicsCaptureItem");
        if (!interop || !createDevice()) return false;
        const HRESULT made = m_window ? interop->CreateForWindow(m_window, IID_PPV_ARGS(&m_item))
                                      : interop->CreateForMonitor(monitor, IID_PPV_ARGS(&m_item));
        if (FAILED(made) || FAILED(m_item->get_Size(&m_poolSize))) return false;
        const auto pools = factory<Capture::IDirect3D11CaptureFramePoolStatics2>(
            L"Windows.Graphics.Capture.Direct3D11CaptureFramePool");
        if (!pools || FAILED(pools->CreateFreeThreaded(m_shared.Get(), kPixels, kBuffers, m_poolSize, &m_pool))
            || FAILED(m_pool->CreateCaptureSession(m_item.Get(), &m_session))) {
            return false;
        }
        ComPtr<Capture::IGraphicsCaptureSession2> cursor;
        if (SUCCEEDED(m_session.As(&cursor))) cursor->put_IsCursorCaptureEnabled(true);
        ComPtr<Capture::IGraphicsCaptureSession3> border;
        if (SUCCEEDED(m_session.As(&border))) border->put_IsBorderRequired(false);
        m_crop = QRect(request[QStringLiteral("x")].toInteger(), request[QStringLiteral("y")].toInteger(),
                       request[QStringLiteral("w")].toInteger(), request[QStringLiteral("h")].toInteger());
        return SUCCEEDED(m_session->StartCapture());
    }

    QSize size() const override {
        return m_crop.isEmpty() ? QSize(m_poolSize.Width, m_poolSize.Height) : m_crop.size();
    }

    Grab grab(QImage& into) override {
        if (m_window && !IsWindow(m_window)) return Grab::Gone;
        ComPtr<Capture::IDirect3D11CaptureFrame> latest;
        ComPtr<Capture::IDirect3D11CaptureFrame> next;
        while (SUCCEEDED(m_pool->TryGetNextFrame(next.ReleaseAndGetAddressOf())) && next) latest = next;
        if (!latest) return Grab::Same;

        SizeInt32 content{};
        ComPtr<Direct3D::IDirect3DSurface> surface;
        ComPtr<Access> access;
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(latest->get_ContentSize(&content)) || FAILED(latest->get_Surface(&surface))
            || FAILED(surface.As(&access)) || FAILED(access->GetInterface(IID_PPV_ARGS(&texture)))) {
            return Grab::Gone;
        }
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        QRect area(0, 0, qMin<int>(content.Width, desc.Width), qMin<int>(content.Height, desc.Height));
        if (!m_crop.isEmpty()) area &= m_crop;
        const bool copied = !area.isEmpty() && copy(texture.Get(), area, into);

        if (content.Width > 0 && content.Height > 0
            && (content.Width != m_poolSize.Width || content.Height != m_poolSize.Height)) {
            latest.Reset();
            next.Reset();
            m_poolSize = content;
            m_pool->Recreate(m_shared.Get(), kPixels, kBuffers, m_poolSize);
        }
        return copied ? Grab::Fresh : Grab::Same;
    }

private:
    bool createDevice() {
        for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                            D3D11_SDK_VERSION, &m_device, nullptr, &m_context))) {
                break;
            }
        }
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IInspectable> shared;
        return m_device && SUCCEEDED(m_device.As(&dxgi))
            && SUCCEEDED(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), shared.ReleaseAndGetAddressOf()))
            && SUCCEEDED(shared.As(&m_shared));
    }

    bool copy(ID3D11Texture2D* texture, const QRect& area, QImage& into) {
        D3D11_TEXTURE2D_DESC desc{};
        if (m_staging) m_staging->GetDesc(&desc);
        if (!m_staging || static_cast<int>(desc.Width) != area.width() || static_cast<int>(desc.Height) != area.height()) {
            texture->GetDesc(&desc);
            desc.Width = static_cast<UINT>(area.width());
            desc.Height = static_cast<UINT>(area.height());
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.MiscFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(m_device->CreateTexture2D(&desc, nullptr, m_staging.ReleaseAndGetAddressOf()))) return false;
        }
        const D3D11_BOX box{static_cast<UINT>(area.x()), static_cast<UINT>(area.y()), 0,
                            static_cast<UINT>(area.x() + area.width()), static_cast<UINT>(area.y() + area.height()), 1};
        m_context->CopySubresourceRegion(m_staging.Get(), 0, 0, 0, 0, texture, 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(m_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
        if (into.size() != area.size() || into.format() != QImage::Format_RGB32) {
            into = QImage(area.size(), QImage::Format_RGB32);
        }
        const auto* data = static_cast<const uchar*>(mapped.pData);
        for (int y = 0; y < area.height(); ++y) {
            std::memcpy(into.scanLine(y), data + static_cast<size_t>(y) * mapped.RowPitch,
                        static_cast<size_t>(area.width()) * 4);
        }
        m_context->Unmap(m_staging.Get(), 0);
        return true;
    }

    HWND m_window{nullptr};
    QRect m_crop;
    SizeInt32 m_poolSize{};
    ComPtr<ID3D11Device> m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    ComPtr<ID3D11Texture2D> m_staging;
    ComPtr<Direct3D::IDirect3DDevice> m_shared;
    ComPtr<Capture::IGraphicsCaptureItem> m_item;
    ComPtr<Capture::IDirect3D11CaptureFramePool> m_pool;
    ComPtr<Capture::IGraphicsCaptureSession> m_session;
};

class DefaultMicrophone : public Microphone {
public:
    ~DefaultMicrophone() override {
        if (m_client) m_client->Stop();
    }

    bool open() {
        ComPtr<IMMDeviceEnumerator> devices;
        ComPtr<IMMDevice> device;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices)))
            || FAILED(devices->GetDefaultAudioEndpoint(eCapture, eConsole, &device))
            || FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                       reinterpret_cast<void**>(m_client.ReleaseAndGetAddressOf())))) {
            return false;
        }
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, kSampleRate, kSampleRate * 2, 2, 16, 0};
        return SUCCEEDED(m_client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                              AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
                                                  | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                              kSecond, 0, &format, nullptr))
            && SUCCEEDED(m_client->GetService(IID_PPV_ARGS(&m_capture))) && SUCCEEDED(m_client->Start());
    }

    QByteArray read() override {
        QByteArray pcm;
        UINT32 waiting = 0;
        while (SUCCEEDED(m_capture->GetNextPacketSize(&waiting)) && waiting > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(m_capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
            const auto bytes = static_cast<qsizetype>(frames) * 2;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) pcm.append(bytes, '\0');
            else pcm.append(reinterpret_cast<const char*>(data), bytes);
            m_capture->ReleaseBuffer(frames);
        }
        return pcm;
    }

private:
    ComPtr<IAudioClient> m_client;
    ComPtr<IAudioCaptureClient> m_capture;
};

}

std::unique_ptr<Screen> openScreen(const QCborMap& request) {
    auto screen = std::make_unique<CaptureScreen>();
    if (!screen->open(request)) return nullptr;
    return screen;
}

std::unique_ptr<Microphone> openMicrophone() {
    auto microphone = std::make_unique<DefaultMicrophone>();
    if (!microphone->open()) return nullptr;
    return microphone;
}

}
