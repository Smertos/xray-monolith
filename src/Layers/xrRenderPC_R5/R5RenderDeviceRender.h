#pragma once

#include "../../Include/xrRender/RenderDeviceRender.h"

#include <memory>

namespace xray { namespace platform { class PlatformRuntime; } }

class R5RenderDeviceRender final : public IRenderDeviceRender
{
public:
    explicit R5RenderDeviceRender(xray::platform::PlatformRuntime& platform);
    ~R5RenderDeviceRender() override;

    void Copy(IRenderDeviceRender&) override;
    void setGamma(float) override;
    void setBrightness(float) override;
    void setContrast(float) override;
    void updateGamma() override;
    void OnDeviceDestroy(BOOL) override;
    void ValidateHW() override;
    void DestroyHW() override;
    void Reset(HWND, u32&, u32&, float&, float&) override;
    void SetupStates() override;
    void OnDeviceCreate(LPCSTR) override;
    void Create(HWND, u32&, u32&, float&, float&, bool) override;
    void SetupGPU(BOOL, BOOL, BOOL) override;
    void overdrawBegin() override;
    void overdrawEnd() override;
    void DeferredLoad(BOOL) override;
    void ResourcesDeferredUpload() override;
    void ResourcesDeferredUnload() override;
    void ResourcesGetMemoryUsage(u32&, u32&, u32&, u32&) override;
    void ResourcesDestroyNecessaryTextures() override;
    void ResourcesStoreNecessaryTextures() override;
    void ResourcesDumpMemoryUsage() override;
    void ResourcesPrefetchCreateTexture(LPCSTR) override;
    bool HWSupportsShaderYUV2RGB() override;
    DeviceState GetDeviceState() override;
    BOOL GetForceGPU_REF() override;
    u32 GetCacheStatPolys() override;
    void Begin() override;
    void Clear() override;
    void End() override;
    void ClearTarget() override;
    void SetCacheXform(Fmatrix&, Fmatrix&) override;
    void SetCacheXform_prev(Fmatrix&, Fmatrix&) override;
    void OnAssetsChanged() override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
