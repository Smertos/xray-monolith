#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine;
import xr.engine13;
import xr.engine2;
import xr.engine4;
import xr.r52;
import xr.r54;
import xr.r56;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5RenderFactory.h"
#include "R5SkyEffects.h"
#include "R5WallmarkProjector.h"

#include "../../Include/xrRender/EnvironmentRender.h"
#include "../../Include/xrRender/LensFlareRender.h"
#include "../../Include/xrRender/RainRender.h"
#include "../../Include/xrRender/StatGraphRender.h"
#include "../../Include/xrRender/ThunderboltDescRender.h"
#include "../../xrEngine/Environment.h"
#include "../../xrEngine/IGame_Persistent.h"
#include "../../xrEngine/thunderbolt.h"
#include "../../xrEngine/xr_efflensflare.h"
#include "../xrRender/DetailModel.h"
#endif
#ifdef DEBUG
#include "../../Include/xrRender/ObjectSpaceRender.h"
#endif
#ifndef XR_MODULES
#include "../../Include/xrRender/ThunderboltRender.h"
#include "../../Include/xrRender/UISequenceVideoItem.h"
#include "../../Include/xrRender/WallMarkArray.h"
#endif
#include "../../Include/xrRender/particles_systems_library_interface.hpp"

#include <mutex>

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
        {
            textures_.emplace_back(textures);
            r5_request_effect_texture(textures);
        }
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
        r5_request_effect_texture(texture);
    }
    void DestroyShader() override
    {
        shader_ = nullptr;
        texture_ = nullptr;
    }
    const shared_str& texture() const { return texture_; }

private:
    shared_str shader_;
    shared_str texture_;
};

class R5ThunderboltDescRender final : public IThunderboltDescRender
{
public:
    void Copy(IThunderboltDescRender& source) override
    {
        mesh_ = checked_adapter<R5ThunderboltDescRender>(source,
            "R5 thunderbolt descriptor adapter received a foreign copy source").mesh_;
    }
    void CreateModel(LPCSTR name) override
    {
        mesh_ = {};
        IReader* file = FS.r_open("$game_meshes$", name);
        if (!file)
        {
            Msg("! R5 cannot open the lightning model '%s'", name ? name : "");
            return;
        }
        CDetail model;
        model.Load(file);
        FS.r_close(file);
        mesh_.texture = model.texture_name;
        r5_request_effect_texture(*mesh_.texture);
        for (u32 index = 0; index != model.number_vertices; ++index)
        {
            const auto& source = model.vertices[index];
            auto& vertex = mesh_.vertices.emplace_back();
            vertex.position = {source.P.x, source.P.y, source.P.z};
            vertex.normal_hemi = 0xffffffff;
            vertex.uv0 = {source.u, source.v};
        }
        mesh_.indices.assign(model.indices, model.indices + model.number_indices);
        model.Unload();
    }
    void DestroyModel() override { mesh_ = {}; }
    const R5SpriteMesh& mesh() const { return mesh_; }

private:
    R5SpriteMesh mesh_;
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
const shared_str& flare_texture(IFlareRender& flare)
{
    return checked_adapter<R5FlareRender>(
        flare, "R5 sky effect received a foreign flare adapter").texture();
}
} // namespace

R5SkyEffects& r5_sky_effects()
{
    static R5SkyEffects effects;
    return effects;
}

namespace
{
std::vector<R5SpriteMesh> tracers;
u32 tracers_frame = 0;
std::vector<R5SpriteMesh>* display_target = nullptr;

// The engine can load weathers and game materials outside the render thread.
std::mutex requested_mutex;
std::vector<shared_str> requested_textures;
}

void r5_request_effect_texture(LPCSTR name)
{
    if (!name || !*name)
        return;
    const std::lock_guard lock(requested_mutex);
    requested_textures.emplace_back(name);
}

std::vector<shared_str> r5_take_requested_effect_textures()
{
    const std::lock_guard lock(requested_mutex);
    return std::exchange(requested_textures, {});
}

void r5_add_tracers(R5SpriteMesh mesh)
{
    // A frame that drew no scene left its tracers.
    if (tracers_frame != Device.dwFrame)
        tracers.clear();
    tracers_frame = Device.dwFrame;
    tracers.push_back(std::move(mesh));
}

std::vector<R5SpriteMesh> r5_take_tracers()
{
    return std::exchange(tracers, {});
}

void r5_collect_displays(std::vector<R5SpriteMesh>* target)
{
    display_target = target;
}

std::vector<R5SpriteMesh>* r5_display_target()
{
    return display_target;
}

R5SpriteMesh r5_sky_sprite_mesh(const R5SkySprite& sprite)
{
    R5SpriteMesh mesh;
    mesh.texture = sprite.texture;
    // The texture runs against "right", as R4 builds these sprites.
    for (const auto& [u, v] : {std::pair{0.f, 0.f}, {0.f, 1.f}, {1.f, 0.f}, {1.f, 1.f}})
    {
        Fvector corner = sprite.center;
        corner.mad(sprite.right, 1.f - 2.f * u).mad(sprite.up, 2.f * v - 1.f);
        auto& vertex = mesh.vertices.emplace_back();
        vertex.position = {corner.x, corner.y, corner.z};
        vertex.normal_hemi = sprite.color;
        vertex.uv0 = {u, v};
    }
    mesh.indices = {0, 1, 2, 2, 1, 3};
    return mesh;
}

// The engine declares the two classes below as friends, so they are global.
// Both follow the R4 adapters of the same name in ../xrRender.
class R5LensFlareRender final : public ILensFlareRender
{
public:
    void Copy(ILensFlareRender& source) override
    {
        checked_adapter<R5LensFlareRender>(source,
            "R5 lens-flare adapter received a foreign copy source");
    }
    void Render(CLensFlare& owner, BOOL sun, BOOL flares, BOOL gradient) override
    {
        const CLensFlareDescriptor& current = *owner.m_Current;
        const float distance =
            g_pGamePersistent->Environment().CurrentEnv->far_plane * 0.75f;
        const auto sprite = [&](const Fvector& center, const Fvector& right, const Fvector& up,
                                float radius, Fcolor color, IFlareRender& flare) {
            R5SkySprite result;
            result.center = center;
            result.right.mul(right, radius * distance);
            result.up.mul(up, radius * distance);
            result.color = color.get();
            result.texture = flare_texture(flare);
            return result;
        };
        R5SkyEffects& effects = r5_sky_effects();
        Fcolor color;
        if (sun && current.m_Flags.is(CLensFlareDescriptor::flSource))
        {
            if (current.m_Source.ignore_color)
                color.set(1.f, 1.f, 1.f, 1.f);
            else
                color.set(owner.LightColor);
            color.a *= owner.m_StateBlend;
            effects.sun = sprite(owner.vecLight, owner.vecX, owner.vecY,
                current.m_Source.fRadius, color,
                const_cast<IFlareRender&>(*current.m_Source.m_pRender));
        }
        if (owner.fBlend < EPS_L)
            return;
        if (flares && current.m_Flags.is(CLensFlareDescriptor::flFlare))
        {
            Fvector right, up;
            right.normalize(owner.vecAxis);
            up.crossproduct(right, owner.vecDir);
            for (const CLensFlareDescriptor::SFlare& flare : current.m_Flares)
            {
                Fvector center;
                center.mul(owner.vecAxis, flare.fPosition);
                center.add(owner.vecCenter);
                color.set(owner.LightColor);
                color.mul_rgba(flare.fOpacity * owner.fBlend * owner.m_StateBlend);
                effects.flares.push_back(sprite(center, right, up, flare.fRadius, color,
                    const_cast<IFlareRender&>(*flare.m_pRender)));
            }
        }
        if (gradient && owner.fGradientValue >= EPS_L &&
            current.m_Flags.is(CLensFlareDescriptor::flGradient))
        {
            color.set(owner.LightColor);
            color.mul_rgba(owner.fGradientValue * owner.m_StateBlend);
            effects.flares.push_back(sprite(owner.vecLight, owner.vecX, owner.vecY,
                current.m_Gradient.fRadius * owner.fGradientValue, color,
                const_cast<IFlareRender&>(*current.m_Gradient.m_pRender)));
        }
    }
    void OnDeviceCreate() override {}
    void OnDeviceDestroy() override {}
};

class R5ThunderboltRender final : public IThunderboltRender
{
public:
    void Copy(IThunderboltRender& source) override
    {
        checked_adapter<R5ThunderboltRender>(source,
            "R5 thunderbolt adapter received a foreign copy source");
    }
    void Render(CEffect_Thunderbolt& owner) override
    {
        // The texture holds two bolts. The second half of the flash flickers.
        const float phase = owner.lightning_phase;
        const float shift = phase > 0.5f ? Random.randI(2) * 0.5f : phase * 0.5f;
        R5SkyEffects& effects = r5_sky_effects();
        effects.lightning = checked_adapter<R5ThunderboltDescRender>(*owner.current->m_pRender,
            "R5 thunderbolt adapter received a foreign descriptor").mesh();
        for (auto& vertex : effects.lightning->vertices)
        {
            Fvector position = {vertex.position[0], vertex.position[1], vertex.position[2]};
            owner.current_xform.transform_tiny(position);
            vertex.position = {position.x, position.y, position.z};
            vertex.uv0[1] += shift;
        }

        // R4 uses the opacity of the top for both.
        const u32 level = iFloor(owner.current->m_GradientTop->fOpacity * phase * 255.f);
        const auto glow = [&](const Fvector& center, SThunderboltDesc::SFlare& flare) {
            R5SkySprite& sprite = effects.lightning_glows.emplace_back();
            sprite.center = center;
            sprite.right.mul(Device.vCameraRight, flare.fRadius.x * owner.lightning_size);
            sprite.up.mul(Device.vCameraTop, -flare.fRadius.y * owner.lightning_size);
            sprite.color = color_rgba(level, level, level, level);
            sprite.texture = flare_texture(*flare.m_pFlare);
        };
        glow(owner.current_xform.c, *owner.current->m_GradientTop);
        glow(owner.lightning_center, *owner.current->m_GradientCenter);
    }
};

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
