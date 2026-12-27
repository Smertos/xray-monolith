#include "../../xrEngine/stdafx.h"
#include "R5RenderFactory.h"
#include "R5WallmarkProjector.h"

#include "../../Include/xrRender/EnvironmentRender.h"
#include "../../Include/xrRender/LensFlareRender.h"
#include "../../Include/xrRender/RainRender.h"
#include "../../Include/xrRender/StatGraphRender.h"
#include "../../Include/xrRender/ThunderboltDescRender.h"
#ifdef DEBUG
#include "../../Include/xrRender/ObjectSpaceRender.h"
#endif
#include "../../Include/xrRender/ThunderboltRender.h"
#include "../../Include/xrRender/UISequenceVideoItem.h"
#include "../../Include/xrRender/WallMarkArray.h"
#include "../../Include/xrRender/particles_systems_library_interface.hpp"

namespace
{
template <typename Concrete, typename Interface>
Concrete& checked_adapter(Interface& source, LPCSTR product)
{
    Concrete* adapter = dynamic_cast<Concrete*>(&source);
    R_ASSERT2(adapter, product);
    if (!adapter)
        FATAL(product);
    return *adapter;
}

template <typename Concrete, typename Interface>
void destroy_adapter(Interface* object, LPCSTR product)
{
    Concrete* adapter = dynamic_cast<Concrete*>(object);
    R_ASSERT2(adapter, product);
    if (!adapter)
        FATAL(product);
    xr_delete(adapter);
}

class R5EmptyParticleLibrary final : public particles_systems::library_interface
{
public:
    PS::CPGDef const* const* particles_group_begin() const override { return nullptr; }
    PS::CPGDef const* const* particles_group_end() const override { return nullptr; }
    void particles_group_next(PS::CPGDef const* const*& iterator) const override { iterator = nullptr; }
    shared_str const& particles_group_id(PS::CPGDef const&) const override { return empty_id_; }

private:
    shared_str empty_id_;
};

class R5EnvironmentRender final : public IEnvironmentRender
{
public:
    void Copy(IEnvironmentRender& source) override
    {
        device_created_ = checked_adapter<R5EnvironmentRender>(source,
            "R5 environment adapter received a foreign copy source").device_created_;
    }
    void OnFrame(CEnvironment&) override {}
    void OnLoad() override {}
    void OnUnload() override {}
    void RenderSky(CEnvironment&, bool) override {}
    void RenderClouds(CEnvironment&) override {}
    void OnDeviceCreate() override { device_created_ = true; }
    void OnDeviceDestroy() override { device_created_ = false; }
    particles_systems::library_interface const& particles_systems_library() override { return particles_; }

private:
    R5EmptyParticleLibrary particles_;
    bool device_created_ = false;
};

class R5EnvDescriptorRender final : public IEnvDescriptorRender
{
public:
    void Copy(IEnvDescriptorRender& source) override
    {
        device_created_ = checked_adapter<R5EnvDescriptorRender>(source,
            "R5 environment descriptor adapter received a foreign copy source").device_created_;
    }
    void OnDeviceCreate(CEnvDescriptor&) override { device_created_ = true; }
    void OnDeviceDestroy() override { device_created_ = false; }

private:
    bool device_created_ = false;
};

class R5EnvDescriptorMixerRender final : public IEnvDescriptorMixerRender
{
public:
    void Copy(IEnvDescriptorMixerRender& source) override
    {
        populated_ = checked_adapter<R5EnvDescriptorMixerRender>(source,
            "R5 environment mixer adapter received a foreign copy source").populated_;
    }
    void Destroy() override { populated_ = false; }
    void Clear() override { populated_ = false; }
    void lerp(IEnvDescriptorRender* first, IEnvDescriptorRender* second) override
    {
        populated_ = first && second;
    }

private:
    bool populated_ = false;
};

class R5WallMarkArray final : public IWallMarkArray
{
public:
    void Copy(IWallMarkArray& source) override
    {
        textures_ = checked_adapter<R5WallMarkArray>(source,
            "R5 wallmark adapter received a foreign copy source").textures_;
    }
    void AppendMark(LPCSTR textures) override
    {
        if (textures && *textures)
            textures_.emplace_back(textures);
    }
    void clear() override { textures_.clear(); }
    bool empty() override { return textures_.empty(); }
    shared_str random_texture() const
    {
        return textures_.empty() ? shared_str() :
            textures_[Random.randI(0, static_cast<int>(textures_.size()))];
    }
    wm_shader GenerateWallmark() override
    {
        wm_shader result;
        if (!textures_.empty())
            result->create("effects\\wallmark", *random_texture());
        return result;
    }

private:
    xr_vector<shared_str> textures_;
};

class R5FlareRender final : public IFlareRender
{
public:
    void Copy(IFlareRender& source) override
    {
        const R5FlareRender& adapter = checked_adapter<R5FlareRender>(source,
            "R5 flare adapter received a foreign copy source");
        shader_ = adapter.shader_;
        texture_ = adapter.texture_;
    }
    void CreateShader(LPCSTR shader, LPCSTR texture) override
    {
        shader_ = shader;
        texture_ = texture;
    }
    void DestroyShader() override
    {
        shader_ = nullptr;
        texture_ = nullptr;
    }

private:
    shared_str shader_;
    shared_str texture_;
};

class R5ThunderboltRender final : public IThunderboltRender
{
public:
    void Copy(IThunderboltRender& source) override
    {
        checked_adapter<R5ThunderboltRender>(source,
            "R5 thunderbolt adapter received a foreign copy source");
    }
    void Render(CEffect_Thunderbolt&) override {}
};

class R5ThunderboltDescRender final : public IThunderboltDescRender
{
public:
    void Copy(IThunderboltDescRender& source) override
    {
        model_ = checked_adapter<R5ThunderboltDescRender>(source,
            "R5 thunderbolt descriptor adapter received a foreign copy source").model_;
    }
    void CreateModel(LPCSTR model) override { model_ = model; }
    void DestroyModel() override { model_ = nullptr; }

private:
    shared_str model_;
};

class R5RainRender final : public IRainRender
{
public:
    R5RainRender() { bounds_.set(Fvector().set(0.f, 0.f, 0.f), 0.f); }
    void Copy(IRainRender& source) override
    {
        bounds_ = checked_adapter<R5RainRender>(source,
            "R5 rain adapter received a foreign copy source").bounds_;
    }
    void Render(CEffect_Rain&) override {}
    const Fsphere& GetDropBounds() const override { return bounds_; }

private:
    Fsphere bounds_;
};

class R5LensFlareRender final : public ILensFlareRender
{
public:
    void Copy(ILensFlareRender& source) override
    {
        device_created_ = checked_adapter<R5LensFlareRender>(source,
            "R5 lens-flare adapter received a foreign copy source").device_created_;
    }
    void Render(CLensFlare&, BOOL, BOOL, BOOL) override {}
    void OnDeviceCreate() override { device_created_ = true; }
    void OnDeviceDestroy() override { device_created_ = false; }

private:
    bool device_created_ = false;
};

class R5StatGraphRender final : public IStatGraphRender
{
public:
    void Copy(IStatGraphRender& source) override
    {
        device_created_ = checked_adapter<R5StatGraphRender>(source,
            "R5 stat-graph adapter received a foreign copy source").device_created_;
    }
    void OnDeviceCreate() override { device_created_ = true; }
    void OnDeviceDestroy() override { device_created_ = false; }
    void OnRender(CStatGraph&) override {}

private:
    bool device_created_ = false;
};

#ifdef DEBUG
class R5ObjectSpaceRender final : public IObjectSpaceRender
{
public:
    void Copy(IObjectSpaceRender& source) override
    {
        checked_adapter<R5ObjectSpaceRender>(source,
            "R5 object-space adapter received a foreign copy source");
    }
    void dbgRender() override {}
    void dbgAddSphere(const Fsphere&, u32) override {}
    void SetShader() override {}
};
#endif

class R5UISequenceVideoItem final : public IUISequenceVideoItem
{
public:
    void Copy(IUISequenceVideoItem& source) override
    {
        const R5UISequenceVideoItem& adapter = checked_adapter<R5UISequenceVideoItem>(source,
            "R5 sequence-video adapter received a foreign copy source");
        captured_ = adapter.captured_;
        playing_ = adapter.playing_;
    }
    bool HasTexture() override { return captured_; }
    void CaptureTexture() override { captured_ = true; }
    void ResetTexture() override { captured_ = false; }
    BOOL video_IsPlaying() override { return playing_; }
    void video_Sync(u32) override { playing_ = false; }
    void video_Play(BOOL, u32) override { playing_ = true; }
    void video_Stop() override { playing_ = false; }

private:
    bool captured_ = false;
    BOOL playing_ = FALSE;
};
} // namespace

#ifndef _EDITOR
IUISequenceVideoItem* R5RenderFactory::CreateUISequenceVideoItem() { return xr_new<R5UISequenceVideoItem>(); }
void R5RenderFactory::DestroyUISequenceVideoItem(IUISequenceVideoItem* object)
{
    destroy_adapter<R5UISequenceVideoItem>(object, "R5 render factory received a foreign sequence-video adapter");
}

IStatGraphRender* R5RenderFactory::CreateStatGraphRender() { return xr_new<R5StatGraphRender>(); }
void R5RenderFactory::DestroyStatGraphRender(IStatGraphRender* object)
{
    destroy_adapter<R5StatGraphRender>(object, "R5 render factory received a foreign stat-graph adapter");
}

#ifdef DEBUG
IObjectSpaceRender* R5RenderFactory::CreateObjectSpaceRender() { return xr_new<R5ObjectSpaceRender>(); }
void R5RenderFactory::DestroyObjectSpaceRender(IObjectSpaceRender* object)
{
    destroy_adapter<R5ObjectSpaceRender>(object,
        "R5 render factory received a foreign object-space adapter");
}
#endif

shared_str xray::render::r5::r5_random_wallmark_texture(IWallMarkArray& array)
{
    return checked_adapter<R5WallMarkArray>(
        array, "R5 renderer received a foreign wallmark array").random_texture();
}
IWallMarkArray* R5RenderFactory::CreateWallMarkArray() { return xr_new<R5WallMarkArray>(); }
void R5RenderFactory::DestroyWallMarkArray(IWallMarkArray* object)
{
    destroy_adapter<R5WallMarkArray>(object, "R5 render factory received a foreign wallmark adapter");
}

IFlareRender* R5RenderFactory::CreateFlareRender() { return xr_new<R5FlareRender>(); }
void R5RenderFactory::DestroyFlareRender(IFlareRender* object)
{
    destroy_adapter<R5FlareRender>(object, "R5 render factory received a foreign flare adapter");
}

IThunderboltRender* R5RenderFactory::CreateThunderboltRender() { return xr_new<R5ThunderboltRender>(); }
void R5RenderFactory::DestroyThunderboltRender(IThunderboltRender* object)
{
    destroy_adapter<R5ThunderboltRender>(object, "R5 render factory received a foreign thunderbolt adapter");
}

IThunderboltDescRender* R5RenderFactory::CreateThunderboltDescRender()
{
    return xr_new<R5ThunderboltDescRender>();
}
void R5RenderFactory::DestroyThunderboltDescRender(IThunderboltDescRender* object)
{
    destroy_adapter<R5ThunderboltDescRender>(object,
        "R5 render factory received a foreign thunderbolt descriptor adapter");
}

IRainRender* R5RenderFactory::CreateRainRender() { return xr_new<R5RainRender>(); }
void R5RenderFactory::DestroyRainRender(IRainRender* object)
{
    destroy_adapter<R5RainRender>(object, "R5 render factory received a foreign rain adapter");
}

ILensFlareRender* R5RenderFactory::CreateLensFlareRender() { return xr_new<R5LensFlareRender>(); }
void R5RenderFactory::DestroyLensFlareRender(ILensFlareRender* object)
{
    destroy_adapter<R5LensFlareRender>(object, "R5 render factory received a foreign lens-flare adapter");
}

IEnvironmentRender* R5RenderFactory::CreateEnvironmentRender() { return xr_new<R5EnvironmentRender>(); }
void R5RenderFactory::DestroyEnvironmentRender(IEnvironmentRender* object)
{
    destroy_adapter<R5EnvironmentRender>(object, "R5 render factory received a foreign environment adapter");
}

IEnvDescriptorMixerRender* R5RenderFactory::CreateEnvDescriptorMixerRender()
{
    return xr_new<R5EnvDescriptorMixerRender>();
}
void R5RenderFactory::DestroyEnvDescriptorMixerRender(IEnvDescriptorMixerRender* object)
{
    destroy_adapter<R5EnvDescriptorMixerRender>(object,
        "R5 render factory received a foreign environment mixer adapter");
}

IEnvDescriptorRender* R5RenderFactory::CreateEnvDescriptorRender() { return xr_new<R5EnvDescriptorRender>(); }
void R5RenderFactory::DestroyEnvDescriptorRender(IEnvDescriptorRender* object)
{
    destroy_adapter<R5EnvDescriptorRender>(object,
        "R5 render factory received a foreign environment descriptor adapter");
}
#endif
