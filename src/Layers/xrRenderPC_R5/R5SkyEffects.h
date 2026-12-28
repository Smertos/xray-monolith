#pragma once

#ifndef XR_MODULES
#include "R5GameplayScene.h"

#include "../../xrCore/xrCore.h"
#endif

#include <array>
#include <optional>
#include <vector>

// A sprite of the sky in world space, as the engine describes it: the corners are
// center +- right +- up.
struct R5SkySprite
{
    Fvector center = {};
    Fvector right = {};
    Fvector up = {};
    // D3DCOLOR.
    u32 color = 0;
    shared_str texture;
};

struct R5SpriteMesh
{
    std::vector<xray::render::r5::R5CanonicalVertex> vertices;
    std::vector<std::uint32_t> indices;
    shared_str texture;
};

// What the engine wants to see in the sky in this frame. The adapters of the
// engine fill it when the renderer asks CLensFlare and CEffect_Thunderbolt to
// render, and the renderer turns it into draws.
struct R5SkyEffects
{
    std::optional<R5SkySprite> sun;
    std::optional<R5SpriteMesh> lightning;
    // The glow at the top and the middle of the lightning, only over the sky.
    std::vector<R5SkySprite> lightning_glows;
    std::vector<R5SkySprite> flares;
};

R5SkyEffects& r5_sky_effects();

// Announces the texture of an effect that can appear at any moment. The renderer
// loads it with the level, so that the effect does not wait for its texture.
void r5_request_effect_texture(LPCSTR name);
std::vector<shared_str> r5_take_requested_effect_textures();

// Tracers reach R5 through IUIRender, before the scene that they belong to.
void r5_add_tracers(R5SpriteMesh mesh);
std::vector<R5SpriteMesh> r5_take_tracers();

// While this is set, triangles in world space that the game draws through
// IUIRender are displays of the devices in its hands, and go there.
void r5_collect_displays(std::vector<R5SpriteMesh>* target);
std::vector<R5SpriteMesh>* r5_display_target();

R5SpriteMesh r5_sky_sprite_mesh(const R5SkySprite& sprite);
