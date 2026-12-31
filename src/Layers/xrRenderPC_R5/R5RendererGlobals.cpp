#include "../../xrEngine/stdafx.h"
#include "../../xrEngine/IGame_Persistent.h"
#include "../../xrEngine/XR_IOConsole.h"
#include "../../xrEngine/xr_ioc_cmd.h"
#include "../xrRender/xrRender_console.h"
#include "R5SunCascades.h"

// Defined with the renderer; r2_types.h declares them for R4.
extern float ps_r2_gloss_factor;
extern float ps_r2_gloss_min;
extern int ps_ssfx_gloss_method;
extern int ps_r5_late_input;
extern int ps_r5_pass_times;
extern int ps_r5_swaying_lamp_shadows;
extern int ps_r5_grass_near_first;
extern int ps_r5_one_leaf_copy;
extern int ps_r5_render_scale;
extern int ps_r5_map_filters;
extern float ps_particle_update_coeff;
extern float ps_ssfx_gloss_factor;
extern Fvector3 ps_ssfx_gloss_minmax;

// Engine and game code still consume these renderer settings as process globals.
// R4 owns its instances through the legacy renderer sources; R5 provides the
// corresponding canonical defaults without pulling the DX console implementation in.

float wallmark_range_static = 100.f;
float wallmark_range_skeleton = 50.f;
BOOL r_optimize_calculate_bones = TRUE;

float ps_r__LOD = 0.75f;
float ps_r__ssaDISCARD = 3.5f;
float ps_r__WallmarkTTL = 50.f;
float r_ssaDISCARD = 0.f;
float ps_r2_ssaLOD_A = 64.f;
float ps_r2_ssaLOD_B = 48.f;

// The light that reaches moving objects; LightTrack.cpp reads them.
float ps_r2_dhemi_sky_scale = 0.08f;
float ps_r2_dhemi_light_scale = 0.2f;
float ps_r2_dhemi_light_flow = 0.1f;
int ps_r2_dhemi_count = 5;
float ps_r3_dyn_wet_surf_far = 30.f;
int ps_r3_dyn_wet_surf_sm_res = 256;
float ps_r2_lt_smooth = 1.f;

Flags32 ps_r2_anomaly_flags = {
    R2_AN_FLAG_WATER_REFLECTIONS | R2_AN_FLAG_MBLUR | R2_AN_FLAG_FLARES};

float ps_r__Detail_l_ambient = 0.9f;
float ps_r__Detail_l_aniso = 0.25f;
float ps_r__Detail_density = 0.3f;
float ps_r__Detail_height = 1.0f;
float ps_current_detail_density = 0.6f;
float ps_current_detail_height = 1.0f;
int ps_r__detail_radius = 49;
u32 dm_size = 24;
u32 dm_cache1_line = 12;
u32 dm_cache_line = 49;
u32 dm_cache_size = 2401;
float dm_fade = 47.5f;
u32 dm_current_size = 24;
u32 dm_current_cache1_line = 12;
u32 dm_current_cache_line = 49;
u32 dm_current_cache_size = 2401;
float dm_current_fade = 47.5f;

// Small geometry that is far away; see R5GeometryOptimization.h.
int opt_static = 2;
int opt_dynamic = 2;

int ps_r__tf_Anisotropic = 8;
float ps_r__tf_Mipbias = 0.f;

float sil_glow_max_temp = 0.15f;
float sil_glow_shot_temp = 0.004f;
float sil_glow_cool_temp_rate = 0.01f;

int ps_r2_heatvision = 0;
Fvector4 ps_r2_mask_control = {};
Fvector ps_r2_drops_control = {0.f, 1.15f, 0.f};
int heat_vision_cooldown = 1;
float heat_vision_cooldown_time = 20000.f;
int heat_vision_zombie_cold = 0;
int ps_r4_hdr10_pda = 0;
float hud_fov_aim_factor = 0.f;

Fvector3 ps_r2_dof = { -1.25f, 0.f, 600.f };
float ps_r2_dof_sky = 30.f;
float ps_r2_dof_kernel_size = 0.25f;

Fvector4 ps_ssfx_wind_trees = { 11.0f, 0.15f, 0.5f, 0.15f };
Fvector4 ps_ssfx_grass_interactive = { 0.0f, 0.0f, 2000.0f, 1.0f };
Fvector4 ps_ssfx_int_grass_params_1 = { 1.0f, 1.0f, 1.0f, 25.0f };
Fvector4 ps_ssfx_int_grass_params_2 = { 1.0f, 5.0f, 1.0f, 1.0f };
Fvector4 ps_ssfx_grass_shadows = { 0.0f, 0.35f, 30.0f, 0.0f };
int ps_ssfx_terrain_grass_align = 0;
float ps_ssfx_terrain_grass_slope = 1.0f;

Flags32 ps_r2_ls_flags = {
    R2FLAG_SUN |
    R2FLAG_EXP_DONT_TEST_UNSHADOWED |
    R2FLAG_USE_NVSTENCIL |
    R2FLAG_EXP_SPLIT_SCENE |
    R2FLAG_EXP_MT_CALC |
    R3FLAG_DYN_WET_SURF |
    R3FLAG_VOLUMETRIC_SMOKE |
    R2FLAG_DETAIL_BUMP |
    R2FLAG_SOFT_PARTICLES |
    R2FLAG_SOFT_WATER |
    R2FLAG_STEEP_PARALLAX |
    R2FLAG_SUN_FOCUS |
    R2FLAG_SUN_TSM |
    R2FLAG_TONEMAP |
    R2FLAG_VOLUMETRIC_LIGHTS
};
u32 ps_r_sun_quality = 1;
xr_token qsun_quality_token[] = {{"st_opt_low", 0}, {"st_opt_medium", 1}, {"st_opt_high", 2},
    {"st_opt_ultra", 3}, {"st_opt_extreme", 4}, {nullptr, 0}};
u32 ps_r_sun_shafts = 2;
xr_token qsun_shafts_token[] = {
    {"st_opt_low", 1}, {"st_opt_medium", 2}, {"st_opt_high", 3}, {nullptr, 0}};
u32 ps_sunshafts_mode = 2;
// R5 has no screen-space shafts: that mode draws none, and combined draws the
// volumetric part.
xr_token sunshafts_mode_token[] = {
    {"off", 0}, {"volumetric", 1}, {"screen_space", 2}, {"combined", 3}, {nullptr, 0}};
u32 ps_smaa_quality = 3;
xr_token smaa_quality_token[] = {
    { "off", 0 },
    { "low", 1 },
    { "medium", 2 },
    { "high", 3 },
    { "ultra", 4 },
    { 0, 0 }
};
int ps_r2_GI_depth = 1;
int ps_r2_GI_photons = 16;
float ps_r2_GI_clip = EPS_L;
float ps_r2_GI_refl = .9f;
float ps_r2_ls_depth_scale = 1.00001f;
float ps_r2_ls_depth_bias = -0.001f;
float ps_r2_ls_squality = 1.0f;
float ps_r2_slight_fade = 0.5f;
Fvector3 ps_ssfx_shadows = { 256.f, 1536.f, 0.f };
float ps_r2_tonemap_middlegray = 1.f;
float ps_r2_tonemap_adaptation = 1.f;
float ps_r2_tonemap_low_lum = .4f;
float ps_r2_tonemap_amount = .7f;
float ps_r2_ls_bloom_threshold = 1.f;
float ps_r2_ls_bloom_kernel_g = 3.f;
float ps_r2_ls_bloom_kernel_scale = .7f;
float ps_r2_tnmp_a = .205f;
float ps_r2_tnmp_b = .35f;
float ps_r2_tnmp_c = .55f;
float ps_r2_tnmp_d = .20f;
float ps_r2_tnmp_e = .02f;
float ps_r2_tnmp_f = .15f;
float ps_r2_tnmp_w = 7.5f;
float ps_r2_tnmp_exposure = 7.f;
float ps_r2_tnmp_gamma = .25f;
float ps_r2_tnmp_onoff = 0.f;
Fvector4 ps_vignette_control = {0.f, 0.f, 0.f, 0.f};
float ps_r2_img_exposure = 1.f;
float ps_r2_img_gamma = 1.f;
float ps_r2_img_saturation = 1.f;
Fvector ps_r2_img_cg = {0.f, 0.f, 0.f};

Flags32 psDeviceFlags2 = { rsOptShadowGeom };
Flags32 ps_actor_shadow_flags = { 0 };

xray::render::r5::R5SunQualitySettings r5_selected_sun_quality()
{
    static const std::uint32_t map_size = xray::render::r5::r5_shadow_map_size(Core.Params);
    return xray::render::r5::r5_sun_quality(
        static_cast<xray::render::r5::R5SunQuality>(ps_r_sun_quality), map_size);
}

namespace
{
// R4 CCC_Dof and the commands for its parts: near < focus < far, and the game, which
// moves these distances while the player aims or reloads, learns the new ones.
template <class Command>
class DepthOfFieldCommand : public Command
{
public:
    using Command::Command;

    void Execute(LPCSTR args) override
    {
        const Fvector3 previous = ps_r2_dof;
        Command::Execute(args);
        if (ps_r2_dof.x > ps_r2_dof.y - .1f || ps_r2_dof.z < ps_r2_dof.y + .1f)
        {
            ps_r2_dof = previous;
            Msg("~ %s: near, focus, and far must grow by 0.1 or more", this->cName);
        }
        else if (g_pGamePersistent)
            g_pGamePersistent->SetBaseDof(ps_r2_dof);
    }
};
using DofDistances = DepthOfFieldCommand<CCC_Vector3>;
using DofDistance = DepthOfFieldCommand<CCC_Float>;
}

// R4 computes the sizes of its grass cache from the radius. They take effect with
// the next CDetailManager.
class CCC_DetailRadius final : public CCC_Integer
{
public:
    using CCC_Integer::CCC_Integer;

    void Execute(LPCSTR arguments) override
    {
        CCC_Integer::Execute(arguments);
        dm_current_size = static_cast<u32>(*value / 4 * 2);
        dm_current_cache1_line = dm_current_size * 2 / 4;
        dm_current_cache_line = dm_current_size + 1 + dm_current_size;
        dm_current_cache_size = dm_current_cache_line * dm_current_cache_line;
        dm_current_fade = static_cast<float>(2 * dm_current_size) - .5f;
    }
};

void xrRender_initconsole()
{
    Fvector minimum;
    Fvector maximum;
    minimum.set(-10000.f, -10000.f, 0.f);
    maximum.set(10000.f, 10000.f, 10000.f);

    CMD4(CCC_Float, "r__geometry_lod", &ps_r__LOD, 0.1f, 1.5f);
    CMD4(CCC_Float, "r__ssa_discard", &ps_r__ssaDISCARD, 0.1f, 64.f);
    CMD4(CCC_Float, "r__wallmark_ttl", &ps_r__WallmarkTTL, 1.f, 600.f);
    CMD4(CCC_Float, "r2_ssa_lod_a", &ps_r2_ssaLOD_A, 16.f, 96.f);
    CMD4(CCC_Float, "r2_ssa_lod_b", &ps_r2_ssaLOD_B, 32.f, 96.f);
    CMD4(CCC_Float, "r__detail_density", &ps_current_detail_density, 0.04f, 1.f);
    CMD4(CCC_DetailRadius, "r__detail_radius", &ps_r__detail_radius, 0, 250);
    CMD3(CCC_Mask, "r__no_scale_on_fade", &psDeviceFlags2, rsNoScale);
    CMD4(CCC_Float, "r__detail_height", &ps_current_detail_height, 0.5f, 2.f);
    CMD4(CCC_Integer, "r__optimize_static_geom", &opt_static, 0, 4);
    CMD4(CCC_Integer, "r__optimize_dynamic_geom", &opt_dynamic, 0, 4);
    CMD3(CCC_Mask, "r__optimize_shadow_geom", &psDeviceFlags2, rsOptShadowGeom);
    CMD4(CCC_Integer, "r__tf_aniso", &ps_r__tf_Anisotropic, 1, 16);
    CMD4(CCC_Float, "r__tf_mipbias", &ps_r__tf_Mipbias, -3.f, 3.f);
    CMD3(CCC_Mask, "r2_sun", &ps_r2_ls_flags, R2FLAG_SUN);
    CMD3(CCC_Token, "r2_sun_quality", &ps_r_sun_quality, qsun_quality_token);
    CMD4(CCC_Integer, "ssfx_terrain_grass_align", &ps_ssfx_terrain_grass_align, 0, 1);
    CMD4(CCC_Float, "ssfx_terrain_grass_slope", &ps_ssfx_terrain_grass_slope, 0.f, 1.f);
    CMD3(CCC_Mask, "r__actor_shadow", &ps_actor_shadow_flags, RFLAG_ACTOR_SHADOW);
    CMD3(CCC_Mask, "r__enable_grass_shadow", &psDeviceFlags2, rsGrassShadow);
    CMD4(CCC_Vector4, "ssfx_grass_shadows", &ps_ssfx_grass_shadows,
        Fvector4().set(0.f, 0.f, 0.f, 0.f), Fvector4().set(3.f, 1.f, 100.f, 100.f));

    CMD4(DofDistances, "r2_dof", &ps_r2_dof, minimum, maximum);
    CMD4(DofDistance, "r2_dof_near", &ps_r2_dof.x, minimum.x, maximum.x);
    CMD4(DofDistance, "r2_dof_focus", &ps_r2_dof.y, minimum.y, maximum.y);
    CMD4(DofDistance, "r2_dof_far", &ps_r2_dof.z, minimum.z, maximum.z);
    CMD3(CCC_Mask, "r2_dof_enable", &ps_r2_ls_flags, R2FLAG_DOF);
    CMD4(CCC_Float, "r2_dof_radius", &ps_r2_dof_kernel_size, .05f, 1.f);
    CMD4(CCC_Float, "r2_dof_sky", &ps_r2_dof_sky, -10000.f, 10000.f);
    CMD3(CCC_Token, "r2_smaa", &ps_smaa_quality, smaa_quality_token);
    CMD3(CCC_Token, "r2_sunshafts_mode", &ps_sunshafts_mode, sunshafts_mode_token);
    CMD3(CCC_Token, "r2_sunshafts_quality", &ps_r_sun_shafts, qsun_shafts_token);
    CMD3(CCC_Mask, "r2_detail_bump", &ps_r2_ls_flags, R2FLAG_DETAIL_BUMP);
    CMD3(CCC_Mask, "r2_steep_parallax", &ps_r2_ls_flags, R2FLAG_STEEP_PARALLAX);
    CMD3(CCC_Mask, "r2_gi", &ps_r2_ls_flags, R2FLAG_GI);
    CMD3(CCC_Mask, "r__lens_flares", &ps_r2_anomaly_flags, R2_AN_FLAG_FLARES);
    CMD4(CCC_Integer, "r2_dhemi_count", &ps_r2_dhemi_count, 4, 25);
    CMD4(CCC_Float, "r2_dhemi_sky_scale", &ps_r2_dhemi_sky_scale, 0.f, 100.f);
    CMD4(CCC_Float, "r2_dhemi_light_scale", &ps_r2_dhemi_light_scale, 0.f, 100.f);
    CMD4(CCC_Float, "r2_dhemi_light_flow", &ps_r2_dhemi_light_flow, 0.f, 1.f);
    CMD4(CCC_Float, "r2_dhemi_smooth", &ps_r2_lt_smooth, 0.f, 10.f);
    CMD4(CCC_Float, "r2_gi_clip", &ps_r2_GI_clip, EPS, 0.1f);
    CMD4(CCC_Integer, "r2_gi_depth", &ps_r2_GI_depth, 1, 5);
    CMD4(CCC_Integer, "r2_gi_photons", &ps_r2_GI_photons, 8, 256);
    CMD4(CCC_Float, "r2_gi_refl", &ps_r2_GI_refl, EPS_L, 0.99f);
    CMD4(CCC_Float, "r2_ls_squality", &ps_r2_ls_squality, .5f, 3.f);
    CMD4(CCC_Integer, "r5_late_input", &ps_r5_late_input, 0, 1);
    CMD4(CCC_Integer, "r5_pass_times", &ps_r5_pass_times, 0, 2);
    CMD4(CCC_Integer, "r5_swaying_lamp_shadows", &ps_r5_swaying_lamp_shadows, 0, 2);
    CMD4(CCC_Integer, "r5_grass_near_first", &ps_r5_grass_near_first, 0, 1);
    CMD4(CCC_Integer, "r5_one_leaf_copy", &ps_r5_one_leaf_copy, 0, 1);
    CMD4(CCC_Integer, "r5_render_scale", &ps_r5_render_scale, 50, 100);
    CMD4(CCC_Integer, "r5_map_filters", &ps_r5_map_filters, 0, 77777);
    CMD4(CCC_Float, "r2_slight_fade", &ps_r2_slight_fade, .2f, 1.f);
    CMD3(CCC_Mask, "r3_dynamic_wet_surfaces", &ps_r2_ls_flags, R3FLAG_DYN_WET_SURF);
    // The shaders of the game read a fixed range instead of the near distance.
    CMD4(CCC_Float, "r3_dynamic_wet_surfaces_far", &ps_r3_dyn_wet_surf_far, 30.f, 100.f);
    CMD4(CCC_Integer, "r3_dynamic_wet_surfaces_sm_res", &ps_r3_dyn_wet_surf_sm_res, 64, 2048);
    CMD4(CCC_Float, "particle_update_mod", &ps_particle_update_coeff, .04f, 10.f);
    CMD3(CCC_Mask, "r2_allow_r1_lights", &ps_r2_ls_flags, R2FLAG_R1LIGHTS);
    CMD3(CCC_Mask, "r2_soft_particles", &ps_r2_ls_flags, R2FLAG_SOFT_PARTICLES);
    CMD3(CCC_Mask, "r2_soft_water", &ps_r2_ls_flags, R2FLAG_SOFT_WATER);
    CMD3(CCC_Mask, "r2_tonemap", &ps_r2_ls_flags, R2FLAG_TONEMAP);
    CMD4(CCC_Float, "r2_tonemap_middlegray", &ps_r2_tonemap_middlegray, 0.f, 2.f);
    CMD4(CCC_Float, "r2_tonemap_adaptation", &ps_r2_tonemap_adaptation, .01f, 10.f);
    CMD4(CCC_Float, "r2_tonemap_lowlum", &ps_r2_tonemap_low_lum, .0001f, 1.f);
    CMD4(CCC_Float, "r2_tonemap_amount", &ps_r2_tonemap_amount, 0.f, 1.f);
    CMD4(CCC_Float, "r2_gloss_factor", &ps_r2_gloss_factor, .001f, 10.f);
    CMD4(CCC_Float, "r2_gloss_min", &ps_r2_gloss_min, .001f, 1.f);
    CMD4(CCC_Integer, "ssfx_gloss_method", &ps_ssfx_gloss_method, 0, 1);
    CMD4(CCC_Vector3, "ssfx_gloss_minmax", &ps_ssfx_gloss_minmax,
        Fvector3().set(0, 0, 0), Fvector3().set(1, 1, 1));
    CMD4(CCC_Float, "ssfx_gloss_factor", &ps_ssfx_gloss_factor, 0.f, 1.f);
    CMD4(CCC_Float, "r2_sun_lumscale", &ps_r2_sun_lumscale, -1.f, 3.f);
    CMD4(CCC_Float, "r2_sun_lumscale_hemi", &ps_r2_sun_lumscale_hemi, 0.f, 3.f);
    CMD4(CCC_Float, "r2_sun_lumscale_amb", &ps_r2_sun_lumscale_amb, 0.f, 3.f);
    CMD4(CCC_Vector3, "r2_sun_lumscale_color", &ps_r2_sun_lumscale_color,
        Fvector3().set(0, 0, 0), Fvector3().set(1, 1, 1));
    CMD4(CCC_Float, "r2_ls_bloom_kernel_scale", &ps_r2_ls_bloom_kernel_scale, .05f, 2.f);
    CMD4(CCC_Float, "r2_ls_bloom_kernel_g", &ps_r2_ls_bloom_kernel_g, 1.f, 7.f);
    CMD4(CCC_Float, "r2_ls_bloom_threshold", &ps_r2_ls_bloom_threshold, 0.f, 1.f);
    CMD3(CCC_Mask, "r2_ls_bloom_fast", &ps_r2_ls_flags, R2FLAG_FASTBLOOM);
    CMD4(CCC_Float, "r2_tnmp_a", &ps_r2_tnmp_a, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_b", &ps_r2_tnmp_b, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_c", &ps_r2_tnmp_c, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_d", &ps_r2_tnmp_d, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_e", &ps_r2_tnmp_e, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_f", &ps_r2_tnmp_f, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_w", &ps_r2_tnmp_w, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_exposure", &ps_r2_tnmp_exposure, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_gamma", &ps_r2_tnmp_gamma, 0.f, 20.f);
    CMD4(CCC_Float, "r2_tnmp_onoff", &ps_r2_tnmp_onoff, 0.f, 1.f);
    Fvector4 vignette_min = {0.f, 0.f, 0.f, 0.f};
    Fvector4 vignette_max = {1.f, 1.f, 1.f, 1.f};
    CMD4(CCC_Vector4, "vignette_control", &ps_vignette_control,
        vignette_min, vignette_max);
    CMD4(CCC_Float, "r__exposure", &ps_r2_img_exposure, .5f, 4.f);
    CMD4(CCC_Float, "r__gamma", &ps_r2_img_gamma, .5f, 2.2f);
    CMD4(CCC_Float, "r__saturation", &ps_r2_img_saturation, 0.f, 2.f);
    Fvector color_grading_min = {0.f, 0.f, 0.f};
    Fvector color_grading_max = {1.f, 1.f, 1.f};
    CMD4(CCC_Vector3, "r__color_grading", &ps_r2_img_cg,
        color_grading_min, color_grading_max);
    CMD4(CCC_Vector4, "r2_mask_control", &ps_r2_mask_control,
        Fvector4().set(0.f, 0.f, 0.f, 0.f), Fvector4().set(10.f, 3.f, 1.f, 1.f));
    CMD4(CCC_Vector3, "r2_drops_control", &ps_r2_drops_control,
        Fvector3().set(0.f, 0.f, 0.f), Fvector3().set(1.f, 2.f, 1.f));
    CMD4(CCC_Float, "r2_ls_depth_scale",
        &ps_r2_ls_depth_scale, .5f, 1.5f);
    CMD4(CCC_Float, "r2_ls_depth_bias",
        &ps_r2_ls_depth_bias, -.5f, .5f);
    CMD4(CCC_Vector3, "ssfx_shadows", &ps_ssfx_shadows,
        Fvector3().set(128.f, 1536.f, 0.f),
        Fvector3().set(1536.f, 4096.f, 0.f));
}
