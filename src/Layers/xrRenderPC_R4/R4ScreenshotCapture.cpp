#include "stdafx.h"
#include "R4ScreenshotCapture.h"

#include "../../xrImageCodec/ImageCodec.h"

#include <array>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace xray::render::r4
{
namespace
{
// Keep GPU readback eligibility aligned with xrImageCodec's documented public 64 Mi-pixel limit.
constexpr std::size_t ImageCodecMaxPixelCount = 64u * 1024u * 1024u;

const char* FormatName(ScreenshotFormat format)
{
    switch (format)
    {
    case ScreenshotFormat::Jpeg: return "jpg";
    case ScreenshotFormat::Png: return "png";
    case ScreenshotFormat::Tga: return "tga";
    }
    return "unknown";
}

xray::image::ImageFormat ToImageFormat(ScreenshotFormat format)
{
    switch (format)
    {
    case ScreenshotFormat::Jpeg: return xray::image::ImageFormat::Jpeg;
    case ScreenshotFormat::Png: return xray::image::ImageFormat::Png;
    case ScreenshotFormat::Tga: return xray::image::ImageFormat::Tga;
    }
    return xray::image::ImageFormat::Tga;
}

class ScreenshotCapture
{
public:
    void Queue(std::uint64_t frame, ScreenshotFormat format, const char* collisionDomain, const char* filename)
    {
        const ScreenshotEnqueueResult result =
            queue_.Enqueue(frame, format, collisionDomain ? collisionDomain : "", filename ? filename : "");
        if (!result.accepted)
        {
            Msg("[XRA-121] request=%llu frame=%llu rejected: queue full (%u)",
                static_cast<unsigned long long>(result.id), static_cast<unsigned long long>(frame),
                static_cast<unsigned>(ScreenshotRequestQueue::Capacity));
            return;
        }

        Msg("[XRA-121] request=%llu frame=%llu queued: %s (%s)",
            static_cast<unsigned long long>(result.id), static_cast<unsigned long long>(frame), result.filename.c_str(),
            FormatName(format));
    }

    void Prepare()
    {
        if (queue_.Empty())
            return;

        if (!HW.pDevice || !HW.pContext || !HW.pBaseRT)
        {
            RetirePending("capture resources unavailable");
            return;
        }

        ID3D11Resource* resource = nullptr;
        HW.pBaseRT->GetResource(&resource);
        if (!resource)
        {
            RetirePending("render target has no resource");
            return;
        }

        ID3D11Texture2D* source = nullptr;
        const HRESULT queryResult = resource->QueryInterface(
            __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&source));
        resource->Release();
        resource = nullptr;
        if (FAILED(queryResult) || !source)
        {
            RetirePending("render target is not a Texture2D", queryResult);
            return;
        }

        D3D11_TEXTURE2D_DESC sourceDesc = {};
        source->GetDesc(&sourceDesc);
        xray::image::PixelFormat pixelFormat;
        if (!ValidateSource(sourceDesc, pixelFormat))
        {
            source->Release();
            RetirePending("unsupported render target");
            return;
        }

        D3D11_TEXTURE2D_DESC stagingDesc = sourceDesc;
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.BindFlags = 0;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        stagingDesc.MiscFlags = 0;

        ID3D11Texture2D* staging = nullptr;
        const HRESULT createResult = HW.pDevice->CreateTexture2D(&stagingDesc, nullptr, &staging);
        if (FAILED(createResult) || !staging)
        {
            source->Release();
            RetirePending("staging texture creation failed", createResult);
            return;
        }

        HW.pContext->CopyResource(staging, source);
        source->Release();
        source = nullptr;

        stagedTexture_ = staging;
        stagedDesc_ = sourceDesc;
        stagedPixelFormat_ = pixelFormat;
        stagedRequests_ = queue_.TakeAll();
        Msg("[XRA-121] prepared %u request(s) from %ux%u render target",
            static_cast<unsigned>(stagedRequests_.size()), sourceDesc.Width, sourceDesc.Height);
    }

    void Complete(HRESULT presentResult)
    {
        if (stagedRequests_.empty())
            return;

        if (FAILED(presentResult))
        {
            const HRESULT removedReason = HW.pDevice ? HW.pDevice->GetDeviceRemovedReason() : E_POINTER;
            Msg("[XRA-121] retiring %u request(s): Present failed hr=0x%08X removed=0x%08X",
                static_cast<unsigned>(stagedRequests_.size()), static_cast<unsigned>(presentResult),
                static_cast<unsigned>(removedReason));
            ClearStaged();
            return;
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const HRESULT mapResult = HW.pContext->Map(stagedTexture_, 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(mapResult) || !mapped.pData)
        {
            Msg("[XRA-121] retiring %u request(s): staging Map failed hr=0x%08X",
                static_cast<unsigned>(stagedRequests_.size()), static_cast<unsigned>(mapResult));
            ClearStaged();
            return;
        }

        std::vector<std::uint8_t> packed;
        const bool copied = CopyMappedRows(mapped, packed);
        HW.pContext->Unmap(stagedTexture_, 0);
        stagedTexture_->Release();
        stagedTexture_ = nullptr;
        if (!copied)
        {
            Msg("[XRA-121] retiring %u request(s): invalid mapped dimensions or RowPitch",
                static_cast<unsigned>(stagedRequests_.size()));
            ClearStaged();
            return;
        }

        EncodeAndWrite(packed);
        ClearStaged();
    }

    void Discard(const char* reason)
    {
        const std::size_t count = queue_.Size() + stagedRequests_.size();
        if (count != 0)
            Msg("[XRA-121] discarded %u request(s): %s", static_cast<unsigned>(count), reason);
        queue_.DiscardAll();
        ClearStaged();
    }

private:
    static bool ValidateSource(const D3D11_TEXTURE2D_DESC& desc, xray::image::PixelFormat& pixelFormat)
    {
        if (desc.Width == 0 || desc.Height == 0 || desc.MipLevels != 1 || desc.ArraySize != 1 ||
            desc.SampleDesc.Count != 1)
            return false;

        const std::size_t width = desc.Width;
        const std::size_t height = desc.Height;
        if (width > std::numeric_limits<std::size_t>::max() / height ||
            width * height > ImageCodecMaxPixelCount)
            return false;

        switch (desc.Format)
        {
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            pixelFormat = xray::image::PixelFormat::R8G8B8A8_UNorm;
            return true;
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
            pixelFormat = xray::image::PixelFormat::B8G8R8A8_UNorm;
            return true;
        default:
            return false;
        }
    }

    bool CopyMappedRows(const D3D11_MAPPED_SUBRESOURCE& mapped, std::vector<std::uint8_t>& packed) const
    {
        const std::size_t width = stagedDesc_.Width;
        const std::size_t height = stagedDesc_.Height;
        if (width > std::numeric_limits<std::size_t>::max() / 4)
            return false;
        const std::size_t rowBytes = width * 4;
        if (mapped.RowPitch < rowBytes || height > std::numeric_limits<std::size_t>::max() / rowBytes)
            return false;
        if (height > 1 && static_cast<std::size_t>(mapped.RowPitch) >
                (std::numeric_limits<std::size_t>::max() - rowBytes) / (height - 1))
            return false;

        try
        {
            packed.resize(rowBytes * height);
        }
        catch (...)
        {
            return false;
        }

        const auto* source = static_cast<const std::uint8_t*>(mapped.pData);
        for (std::size_t row = 0; row < height; ++row)
            std::memcpy(packed.data() + row * rowBytes, source + row * mapped.RowPitch, rowBytes);
        return true;
    }

    void EncodeAndWrite(const std::vector<std::uint8_t>& packed)
    {
        struct CachedEncoding
        {
            bool attempted = false;
            xray::image::EncodeResult result;
        };

        const std::size_t rowPitch = static_cast<std::size_t>(stagedDesc_.Width) * 4;
        const xray::image::ImageView image{packed.data(), packed.size(), stagedDesc_.Width, stagedDesc_.Height,
            rowPitch, stagedPixelFormat_, xray::image::RowOrder::TopToBottom};
        std::array<CachedEncoding, 3> encodings{};

        for (const ScreenshotRequest& request : stagedRequests_)
        {
            const xray::image::ImageFormat outputFormat = ToImageFormat(request.format);
            const std::size_t formatIndex = static_cast<std::size_t>(outputFormat);
            CachedEncoding& cached = encodings[formatIndex];
            if (!cached.attempted)
            {
                cached.attempted = true;
                cached.result = xray::image::EncodeImage(image, outputFormat);
            }

            const xray::image::EncodeResult& encoded = cached.result;
            if (encoded.error != xray::image::EncodeError::None || encoded.bytes.empty() ||
                encoded.bytes.size() > std::numeric_limits<u32>::max())
            {
                Msg("[XRA-121] request=%llu encode failed: %s", static_cast<unsigned long long>(request.id),
                    encoded.detail.empty() ? "no payload" : encoded.detail.c_str());
                continue;
            }

            IWriter* writer = FS.w_open("$screenshots$", request.filename.c_str());
            if (!writer)
            {
                Msg("[XRA-121] request=%llu write failed: %s", static_cast<unsigned long long>(request.id),
                    request.filename.c_str());
                continue;
            }

            writer->w(encoded.bytes.data(), static_cast<u32>(encoded.bytes.size()));
            FS.w_close(writer);
            Msg("[XRA-121] request=%llu wrote %s (%u bytes)", static_cast<unsigned long long>(request.id),
                request.filename.c_str(), static_cast<unsigned>(encoded.bytes.size()));
        }
    }

    void RetirePending(const char* reason, HRESULT result = S_OK)
    {
        const std::size_t count = queue_.Size();
        if (result == S_OK)
            Msg("[XRA-121] retiring %u pending request(s): %s", static_cast<unsigned>(count), reason);
        else
            Msg("[XRA-121] retiring %u pending request(s): %s hr=0x%08X", static_cast<unsigned>(count), reason,
                static_cast<unsigned>(result));
        queue_.DiscardAll();
    }

    void ClearStaged() noexcept
    {
        if (stagedTexture_)
        {
            stagedTexture_->Release();
            stagedTexture_ = nullptr;
        }
        stagedRequests_.clear();
        stagedDesc_ = {};
    }

    ScreenshotRequestQueue queue_;
    ID3D11Texture2D* stagedTexture_ = nullptr;
    D3D11_TEXTURE2D_DESC stagedDesc_ = {};
    xray::image::PixelFormat stagedPixelFormat_ = xray::image::PixelFormat::R8G8B8A8_UNorm;
    std::vector<ScreenshotRequest> stagedRequests_;
};

ScreenshotCapture* capture = nullptr;

ScreenshotCapture* Capture() noexcept
{
    return capture;
}
} // namespace

void QueueScreenshot(
    std::uint64_t frame, ScreenshotFormat format, const char* collisionDomain, const char* filename)
{
    if (!capture)
        capture = xr_new<ScreenshotCapture>();
    capture->Queue(frame, format, collisionDomain, filename);
}

void PrepareScreenshotsForPresent()
{
    if (ScreenshotCapture* activeCapture = Capture())
        activeCapture->Prepare();
}

void CompleteScreenshotPresent(long presentResult)
{
    if (ScreenshotCapture* activeCapture = Capture())
        activeCapture->Complete(static_cast<HRESULT>(presentResult));
}

void DiscardScreenshots(const char* reason)
{
    if (ScreenshotCapture* activeCapture = Capture())
        activeCapture->Discard(reason);
}

void ShutdownScreenshots(const char* reason)
{
    if (ScreenshotCapture* activeCapture = Capture())
    {
        activeCapture->Discard(reason);
        xr_delete(capture);
    }
}
} // namespace xray::render::r4
