#include "../../xrEngine/stdafx.h"
#include "R5RenderInterface.h"
#include "R5SunCascades.h"

#include "R5ControlledRenderable.h"
#include "R5DdsImage.h"
#include "R5DrawPacket.h"
#include "R5FrameEnvironment.h"
#include "R5GameplayScene.h"
#include "R5LightAdapters.h"
#include "R5LightWorld.h"
#include "R5ModelPool.h"
#include "R5ObjectSpecific.h"
#include "R5SkyEffects.h"
#include "R5OrderedDraws.h"
#include "R5ParticleDefinitions.h"
#include "R5RenderDeviceRender.h"
#include "R5RenderTarget.h"
#include "R5StaticVisits.h"
#include "R5SkeletalVisual.h"
#include "R5SpotShadowAtlas.h"
#include "R5UIShader.h"
#include "R5VulkanCore.h"
#include "R5WallmarkProjector.h"

#include "../../xrCDB/Frustum.h"
#include "../../xrCDB/ISpatial.h"
#include "../../xrCore/stream_reader.h"
#include "../../xrEngine/CustomHUD.h"
#include "../../xrEngine/Environment.h"
#include "../../xrEngine/Fmesh.h"
#include "../../xrEngine/GameFont.h"
#include "../../xrEngine/IGame_Level.h"
#include "../../xrEngine/IGame_Persistent.h"
#include "../../xrEngine/thunderbolt.h"
#include "../../xrEngine/xr_efflensflare.h"
#include "../../xrEngine/xr_object.h"
#include "../../xrEngine/Properties.h"
#include "../../xrEngine/SkeletonMotions.h"
#include "../../xrEngine/xrLevel.h"
#include "../../xrParticles/psystem.h"
#include "../xrRender/blenders/Blender_CLSID.h"
#include "../xrRender/DetailManager.h"
#include "../xrRender/DetailModel.h"
#include "../xrRender/ETextureParams.h"
#include "../xrRender/du_cone.h"
#include "../xrRender/du_sphere.h"
#include "../xrRender/xrRender_console.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

extern ENGINE_API BOOL g_bRendering;
extern float psHUD_FOV;
extern Fvector4 ps_vignette_control;
extern float r_ssaDISCARD;
extern float wallmark_range_static;
extern float wallmark_range_skeleton;
float ps_r2_gloss_factor = 4.0f;
float ps_r2_gloss_min = 0.0f;
int ps_ssfx_gloss_method = 0;
float ps_ssfx_gloss_factor = 0.5f;
Fvector3 ps_ssfx_gloss_minmax = {0.0f, 0.92f, 0.0f};
float ps_r2_sun_lumscale = 1.0f;
float ps_r2_sun_lumscale_hemi = 1.0f;
float ps_r2_sun_lumscale_amb = 1.0f;
Fvector3 ps_r2_sun_lumscale_color = {1.f, 1.f, 1.f};
float ps_particle_update_coeff = 1.f;

float ps_r__Tree_w_rot = 10.0f;
float ps_r__Tree_w_speed = 1.0f;
float ps_r__Tree_w_amp = 0.005f;
Fvector ps_r__Tree_Wave = {0.1f, 0.01f, 0.11f};
float ps_r__Tree_SBC = 1.5f;
float ps_r__GLOD_ssa_start = 256.f;
float ps_r__GLOD_ssa_end = 64.f;

namespace
{
struct R5LevelLightRecord
{
    u32 type;
    Fcolor diffuse;
    Fcolor specular;
    Fcolor ambient;
    Fvector position;
    Fvector direction;
    float range;
    float falloff;
    float attenuation0;
    float attenuation1;
    float attenuation2;
    float theta;
    float phi;
};
static_assert(sizeof(R5LevelLightRecord) == 104,
    "R5 level lights must match R4's serialized Flight ABI");

struct R5IndirectLightCache
{
    std::uint64_t source_revision = 0;
    const CDB::MODEL* static_model = nullptr;
    int photons = 0;
    float clip = 0.f;
    float reflection = 0.f;
    std::vector<xray::render::r5::FrameLight> lights;
};

bool rebuild_r4_indirect_lights(R5IndirectLightCache& cache,
    const xray::render::r5::FrameLight& source,
    std::uint64_t source_revision, CDB::COLLIDER& collider,
    const CDB::MODEL* model, const CDB::TRI* triangles,
    const Fvector* vertices)
{
    cache.source_revision = source_revision;
    cache.static_model = model;
    cache.photons = ps_r2_GI_photons;
    cache.clip = ps_r2_GI_clip;
    cache.reflection = ps_r2_GI_refl;
    cache.lights.clear();
    if (!model || !triangles || !vertices || source.range <= EPS_S || ps_r2_GI_photons <= 0)
    {
        return true;
    }

    struct Photon
    {
        Fvector position;
        Fvector direction;
        float energy = 0.f;
    };
    std::vector<Photon> photons;
    photons.reserve(static_cast<std::size_t>(ps_r2_GI_photons));
    CRandom random;
    random.seed(0x12071980);
    const Fvector position = {source.position[0], source.position[1], source.position[2]};
    const Fvector direction = {source.direction[0], source.direction[1], source.direction[2]};
    collider.ray_options(CDB::OPT_CULL | CDB::OPT_ONLYNEAREST);
    for (int iteration = 0; iteration < ps_r2_GI_photons * 8; ++iteration)
    {
        Fvector ray_direction;
        switch (source.type)
        {
        case xray::render::r5::FrameLightType::Point:
            ray_direction.random_dir(random);
            break;
        case xray::render::r5::FrameLightType::Spot:
        case xray::render::r5::FrameLightType::OmniPart:
            ray_direction.random_dir(direction, source.cone, random);
            break;
        default:
            return true;
        }
        ray_direction.normalize();
        collider.ray_query(model, position, ray_direction, source.range);
        if (collider.r_count() == 0)
            continue;
        const CDB::RESULT& result = *collider.r_begin();
        if (result.id < 0 || result.id >= model->get_tris_count())
            continue;
        const CDB::TRI& triangle = triangles[result.id];
        const Fvector triangle_vertices[3] = {
            vertices[triangle.verts[0]],
            vertices[triangle.verts[1]],
            vertices[triangle.verts[2]],
        };
        Fvector normal;
        normal.mknormal(triangle_vertices[0], triangle_vertices[1], triangle_vertices[2]);
        Fvector inverse_direction;
        inverse_direction.invert(ray_direction);
        Photon photon;
        photon.position.mad(position, ray_direction, result.range);
        photon.direction.reflect(ray_direction, normal);
        photon.energy = normal.dotproduct(inverse_direction) * (1.f - result.range / source.range);
        if (photon.energy >= ps_r2_GI_clip)
            photons.push_back(photon);
    }
    std::sort(photons.begin(), photons.end(),
        [](const Photon& left, const Photon& right)
        { return left.energy > right.energy; });
    if (photons.size() > static_cast<std::size_t>(ps_r2_GI_photons))
    {
        photons.resize(static_cast<std::size_t>(ps_r2_GI_photons));
    }
    float total_energy = 0.f;
    for (const Photon& photon : photons)
        total_energy += photon.energy;
    if (total_energy <= EPS_S)
        return true;
    const float energy_scale = ps_r2_GI_refl / total_energy;
    const float source_energy = (source.color[0] + source.color[1] + source.color[2]) / 3.f;
    cache.lights.reserve(photons.size());
    for (const Photon& photon : photons)
    {
        const float reflected_energy = photon.energy * energy_scale;
        const float light_energy = source_energy * reflected_energy;
        if (light_energy < ps_r2_GI_clip)
            continue;
        constexpr float minimum_energy = 1.f / 255.f;
        const float range = (light_energy - minimum_energy) / minimum_energy;
        if (range < 0.1f)
            continue;
        xray::render::r5::FrameLight reflected;
        reflected.type = xray::render::r5::FrameLightType::Reflected;
        reflected.shadow = false;
        reflected.position[0] = photon.position.x;
        reflected.position[1] = photon.position.y;
        reflected.position[2] = photon.position.z;
        reflected.direction[0] = photon.direction.x;
        reflected.direction[1] = photon.direction.y;
        reflected.direction[2] = photon.direction.z;
        reflected.color[0] = source.color[0] * reflected_energy;
        reflected.color[1] = source.color[1] * reflected_energy;
        reflected.color[2] = source.color[2] * reflected_energy;
        reflected.color[3] = source.color[3];
        reflected.range = range;
        reflected.cone = PI;
        cache.lights.push_back(std::move(reflected));
    }
    return true;
}

using xray::render::r5::CombineDraw;
using xray::render::r5::CombineGlobalsBlock;
using xray::render::r5::complete_layout_equal;
using xray::render::r5::DeferredDynamicDraw;
using xray::render::r5::DeferredStaticLmhDraw;
using xray::render::r5::DeferredStaticTransformBlock;
using xray::render::r5::DynamicIndexedDraw;
using xray::render::r5::DynamicLightBlock;
using xray::render::r5::EmissiveDraw;
using xray::render::r5::GeometryOwnerToken;
using xray::render::r5::GeometryRecord;
using xray::render::r5::GeometrySlice;
using xray::render::r5::IndexedDraw;
using xray::render::r5::LightVolumeGlobalsBlock;
using xray::render::r5::LodDraw;
using xray::render::r5::MainPassCompatibility;
using xray::render::r5::Matrix4x4;
using xray::render::r5::MeshHandle;
using xray::render::r5::ParticleEffectDefinition;
using xray::render::r5::ParticleGroupDefinition;
using xray::render::r5::ParticleGroupEffect;
using xray::render::r5::ParticleLibrary;
using xray::render::r5::PointLightDraw;
using xray::render::r5::PostCombineGlobalsBlock;
using xray::render::r5::R4EmissiveRecipe;
using xray::render::r5::R4MaterialRecipe;
using xray::render::r5::R4SurfaceLighting;
using xray::render::r5::R4SurfaceTexture;
using xray::render::r5::R4StaticGlobalsBlock;
using xray::render::r5::R4MaterialTextures;
using xray::render::r5::R4MaterialTextureCount;
using xray::render::r5::RenderDomain;
using xray::render::r5::SampledImageInfo;
using xray::render::r5::SampledOpaqueMaterialHandle;
using xray::render::r5::SampledOpaqueMaterialRecord;
using xray::render::r5::ShadowModelDraw;
using xray::render::r5::ShadowStaticDraw;
using xray::render::r5::ShadowTreeDraw;
using xray::render::r5::SpotLightDraw;
using xray::render::r5::SpotLightGlobalsBlock;
using xray::render::r5::SpotShadowLightDraw;
using xray::render::r5::SpotShadowPass;
using xray::render::r5::StaticMeshData;
using xray::render::r5::SunLightDraw;
using xray::render::r5::SunLightGlobalsBlock;
using xray::render::r5::texture_format_srgb;
using xray::render::r5::TextureHandle;
using xray::render::r5::TreeConstantsBlock;
using xray::render::r5::TreeDraw;
using xray::render::r5::valid;
using xray::render::r5::valid_handle_value;
using xray::render::r5::valid_owner_token;
using xray::render::r5::validate_geometry_bounds;
using xray::render::r5::validate_main_pass_compatibility;
using xray::render::r5::validate_world_material_contract;
using xray::render::r5::validate_world_submission;
using xray::render::r5::vertex_position_texcoord_layout;
using xray::render::r5::vertex_tree_layout;
using xray::render::r5::VertexDeferredModel;
using xray::render::r5::VertexDeferredStaticLmh;
using xray::render::r5::VertexLod;
using xray::render::r5::VertexPositionColor;
using xray::render::r5::VertexPositionTexcoord;
using xray::render::r5::VertexTree;
using xray::render::r5::WorldDrawKind;
using xray::render::r5::WorldPipelineCompatibility;
using xray::render::r5::WorldPipelineHandle;
using xray::render::r5::WorldQueuePhase;
using xray::render::r5::WorldSubmission;
using xray::render::r5::WorldSubmissionFlags;
using xray::render::r5::WorldTopology;

constexpr std::size_t world_queue_capacity = 65536;

constexpr std::size_t r4_terrain_mask_texture_index = 0;
constexpr std::size_t r4_terrain_detail_texture_first = 1;
constexpr std::size_t r4_terrain_normal_texture_first = 5;

static_assert(r4_terrain_detail_texture_first == r4_terrain_mask_texture_index + 1);
static_assert(r4_terrain_normal_texture_first == r4_terrain_detail_texture_first + 4);
static_assert(r4_terrain_normal_texture_first + 4 == R4MaterialTextureCount);

#pragma pack(push, 4)
struct R4BlenderDescription
{
    CLASS_ID class_id = {};
    char name[128] = {};
    char computer[32] = {};
    u32 time = 0;
    u16 version = 0;
};
#pragma pack(pop)

static_assert(sizeof(R4BlenderDescription) == 176,
    "R5 must read the exact R4 CBlender_DESC archive ABI");

struct R4MaterialRecipeData
{
    R4MaterialRecipe recipe = R4MaterialRecipe::Opaque;
    std::string detail_texture;
    std::array<std::string, 4> terrain_layers;
    // IBlender priority; 2 and 3 select the R4 forward pass.
    std::int32_t priority = 1;
};

bool read_r4_property(IReader& reader, u32 expected_type, void* data = nullptr,
    std::size_t size = 0)
{
    if (reader.elapsed() < static_cast<int>(sizeof(u32)))
        return false;
    const u32 type = reader.r_u32();
    xr_string name;
    reader.r_stringZ(name);
    if (type != expected_type || reader.elapsed() < static_cast<int>(size))
        return false;
    if (data && size != 0)
        reader.r(data, size);
    return true;
}

bool read_r4_terrain_recipe(IReader& record, u16 version, R4MaterialRecipeData& recipe)
{
    if (version < 3)
        return false;
    xrP_Integer priority;
    xrP_BOOL strict_sorting;
    string64 base_texture = {};
    string64 base_transform = {};
    string64 detail_texture = {};
    string64 detail_transform = {};
    std::array<std::array<char, 64>, 4> layers = {};
    if (!read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_INTEGER, &priority, sizeof(priority)) ||
        !read_r4_property(record, xrPID_BOOL, &strict_sorting, sizeof(strict_sorting)) ||
        !read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_TEXTURE, base_texture, sizeof(base_texture)) ||
        !read_r4_property(record, xrPID_MATRIX, base_transform, sizeof(base_transform)) ||
        !read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_TEXTURE, detail_texture, sizeof(detail_texture)) ||
        !read_r4_property(record, xrPID_MATRIX, detail_transform, sizeof(detail_transform)))
    {
        return false;
    }
    for (auto& layer : layers)
    {
        if (!read_r4_property(record, xrPID_TEXTURE, layer.data(), layer.size()))
            return false;
        layer.back() = '\0';
    }
    detail_texture[sizeof(detail_texture) - 1] = '\0';
    recipe.recipe = R4MaterialRecipe::Terrain;
    recipe.detail_texture = detail_texture;
    for (std::size_t index = 0; index < layers.size(); ++index)
        recipe.terrain_layers[index] = layers[index].data();
    return true;
}

// The properties that the tree and the model blender of R4 have in common.
struct R4SurfaceProperties
{
    bool strict_sorting = false;
    bool uses_alpha = false;
};

bool read_r4_surface_properties(IReader& record, R4SurfaceProperties& properties)
{
    xrP_Integer priority;
    xrP_BOOL strict_sorting;
    string64 base_texture = {};
    string64 base_transform = {};
    xrP_BOOL uses_alpha;
    if (!read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_INTEGER, &priority, sizeof(priority)) ||
        !read_r4_property(record, xrPID_BOOL, &strict_sorting, sizeof(strict_sorting)) ||
        !read_r4_property(record, xrPID_MARKER) ||
        !read_r4_property(record, xrPID_TEXTURE, base_texture, sizeof(base_texture)) ||
        !read_r4_property(record, xrPID_MATRIX, base_transform, sizeof(base_transform)) ||
        !read_r4_property(record, xrPID_BOOL, &uses_alpha, sizeof(uses_alpha)))
    {
        return false;
    }
    properties = {strict_sorting.value != FALSE, uses_alpha.value != FALSE};
    return true;
}

bool read_r4_tree_recipe(IReader& record, u16 version, R4MaterialRecipeData& recipe)
{
    R4SurfaceProperties properties;
    xrP_BOOL object_lod;
    if (!read_r4_surface_properties(record, properties))
        return false;
    object_lod.value = FALSE;
    if (version >= 1 && !read_r4_property(record, xrPID_BOOL, &object_lod, sizeof(object_lod)))
        return false;
    recipe.recipe = object_lod.value ?
        (properties.uses_alpha ? R4MaterialRecipe::TreeStaticBlend : R4MaterialRecipe::TreeStatic) :
        (properties.uses_alpha ? R4MaterialRecipe::TreeWindBlend : R4MaterialRecipe::TreeWind);
    return true;
}

bool read_r4_model_recipe(IReader& record, u16 version, R4MaterialRecipeData& recipe)
{
    // The first version had no alpha.
    if (version == 0)
        return true;
    R4SurfaceProperties properties;
    xrP_Integer reference;
    if (!read_r4_surface_properties(record, properties) ||
        !read_r4_property(record, xrPID_INTEGER, &reference, sizeof(reference)))
    {
        return false;
    }
    if (xray::render::r5::r4_cuts_model(
            properties.uses_alpha, reference.value, properties.strict_sorting))
    {
        recipe.recipe = R4MaterialRecipe::AlphaTest;
    }
    return true;
}

bool load_r4_material_recipes(
    std::unordered_map<std::string, R4MaterialRecipeData>& recipes) noexcept
{
    recipes.clear();
    IReader* library = FS.r_open("$game_data$", "shaders.xr");
    if (!library)
        return false;
    IReader* blender_chunk = library->open_chunk(2);
    if (!blender_chunk)
    {
        FS.r_close(library);
        return false;
    }

    bool loaded = true;
    try
    {
        for (u32 index = 0;; ++index)
        {
            IReader* record = blender_chunk->open_chunk(index);
            if (!record)
                break;
            if (record->length() < sizeof(R4BlenderDescription))
            {
                record->close();
                loaded = false;
                break;
            }
            R4BlenderDescription description;
            record->r(&description, sizeof(description));
            description.name[sizeof(description.name) - 1] = '\0';

            R4MaterialRecipeData recipe;
            xrP_Integer priority;
            if (read_r4_property(*record, xrPID_MARKER) &&
                read_r4_property(*record, xrPID_INTEGER, &priority, sizeof(priority)))
            {
                recipe.priority = priority.value;
            }
            record->seek(sizeof(description));
            if (description.class_id == B_DEFAULT_AREF ||
                description.class_id == B_VERT_AREF ||
                description.class_id == B_DETAIL)
            {
                recipe.recipe = R4MaterialRecipe::AlphaTest;
            }
            else if (description.class_id == B_BmmD &&
                     !read_r4_terrain_recipe(*record, description.version, recipe))
                loaded = false;
            else if (description.class_id == B_TREE &&
                     !read_r4_tree_recipe(*record, description.version, recipe))
                loaded = false;
            else if (description.class_id == B_MODEL &&
                     !read_r4_model_recipe(*record, description.version, recipe))
                loaded = false;
            record->close();
            if (!loaded)
                break;
            recipes.emplace(description.name, recipe);
        }
    }
    catch (...)
    {
        loaded = false;
    }
    blender_chunk->close();
    FS.r_close(library);
    if (!loaded)
        recipes.clear();
    return loaded;
}
constexpr float r4_default_bone_calculation_ssa = 0.006f;

struct R5LevelPortalDisk
{
    u16 sector_front;
    u16 sector_back;
    svector<Fvector, 6> vertices;
};

struct R5LevelPortal
{
    u16 sector_front = 0;
    u16 sector_back = 0;
    svector<Fvector, 6> vertices;
    Fplane plane;
    Fsphere sphere;
};

struct R5LevelSector final : IRender_Sector
{
    u32 id = 0;
    R5RenderVisual* root = nullptr;
    std::vector<u16> portals;
};

bool finite_matrix(const Fmatrix& matrix) noexcept
{
    for (const auto& row : matrix.m)
    {
        for (float element : row)
        {
            if (!std::isfinite(element))
                return false;
        }
    }
    return true;
}

bool finite_vector(const Fvector& vector) noexcept
{
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

std::uint64_t allocate_geometry_owner_identity() noexcept
{
    static std::atomic<std::uint64_t> next_identity{1};
    std::uint64_t identity = next_identity.fetch_add(1, std::memory_order_relaxed);
    if (identity == 0)
        identity = next_identity.fetch_add(1, std::memory_order_relaxed);
    return identity;
}

class PendingMeshOwner final
{
  public:
    PendingMeshOwner(R5RenderDeviceRender& device, MeshHandle mesh,
        MeshHandle& published_mesh) noexcept
        : m_device(device), m_mesh(mesh), m_published_mesh(&published_mesh)
    {
    }
    PendingMeshOwner(const PendingMeshOwner&) = delete;
    PendingMeshOwner& operator=(const PendingMeshOwner&) = delete;

    ~PendingMeshOwner()
    {
        const bool destroyed = destroy();
        R_ASSERT2(destroyed, "R5 pending indexed mesh rollback failed");
    }

    bool destroy() noexcept
    {
        if (!valid_handle_value(m_mesh))
            return true;
        if (!m_device.destroy_mesh(m_mesh))
            return false;
        m_mesh = {};
        if (m_published_mesh)
            *m_published_mesh = {};
        return true;
    }

    void release() noexcept
    {
        m_mesh = {};
        m_published_mesh = nullptr;
    }

  private:
    R5RenderDeviceRender& m_device;
    MeshHandle m_mesh;
    MeshHandle* m_published_mesh = nullptr;
};

constexpr u32 rgba8(u32 red, u32 green, u32 blue, u32 alpha = 255) noexcept
{
    return red | (green << 8) | (blue << 16) | (alpha << 24);
}

constexpr u32 red = rgba8(255, 0, 0);
constexpr u32 green = rgba8(0, 255, 0);
constexpr u32 blue = rgba8(0, 0, 255);
constexpr u32 yellow = rgba8(255, 255, 0);
constexpr u32 magenta = rgba8(255, 0, 255);
constexpr u32 cyan = rgba8(0, 255, 255);

constexpr std::array<VertexPositionColor, 24> cube_vertices = {{
    {{-0.5f, -0.5f, -0.5f}, red},
    {{-0.5f, 0.5f, -0.5f}, red},
    {{0.5f, 0.5f, -0.5f}, red},
    {{0.5f, -0.5f, -0.5f}, red},
    {{-0.5f, -0.5f, 0.5f}, green},
    {{0.5f, -0.5f, 0.5f}, green},
    {{0.5f, 0.5f, 0.5f}, green},
    {{-0.5f, 0.5f, 0.5f}, green},
    {{-0.5f, -0.5f, -0.5f}, blue},
    {{-0.5f, -0.5f, 0.5f}, blue},
    {{-0.5f, 0.5f, 0.5f}, blue},
    {{-0.5f, 0.5f, -0.5f}, blue},
    {{0.5f, -0.5f, -0.5f}, yellow},
    {{0.5f, 0.5f, -0.5f}, yellow},
    {{0.5f, 0.5f, 0.5f}, yellow},
    {{0.5f, -0.5f, 0.5f}, yellow},
    {{-0.5f, -0.5f, -0.5f}, magenta},
    {{0.5f, -0.5f, -0.5f}, magenta},
    {{0.5f, -0.5f, 0.5f}, magenta},
    {{-0.5f, -0.5f, 0.5f}, magenta},
    {{-0.5f, 0.5f, -0.5f}, cyan},
    {{-0.5f, 0.5f, 0.5f}, cyan},
    {{0.5f, 0.5f, 0.5f}, cyan},
    {{0.5f, 0.5f, -0.5f}, cyan},
}};

constexpr std::array<std::uint16_t, 36> cube_indices = {{
    0,
    1,
    2,
    0,
    2,
    3,
    4,
    5,
    6,
    4,
    6,
    7,
    8,
    9,
    10,
    8,
    10,
    11,
    0,
    1,
    2,
    0,
    2,
    3,
    4,
    5,
    6,
    4,
    6,
    7,
    8,
    9,
    10,
    8,
    10,
    11,
}};

constexpr GeometrySlice cube_primary_slice = {0, 12, 0, 18};
constexpr GeometrySlice cube_secondary_slice = {12, 12, 18, 18};

constexpr xray::render::r5::GeometryBounds cube_bounds = {
    {0.f, 0.f, 0.f}, 0.8660254f, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};

constexpr std::array<VertexPositionTexcoord, 4> sampled_quad_vertices = {{
    {{-0.5f, -0.5f, 0.f}, {0.f, 1.f}},
    {{-0.5f, 0.5f, 0.f}, {0.f, 0.f}},
    {{0.5f, 0.5f, 0.f}, {1.f, 0.f}},
    {{0.5f, -0.5f, 0.f}, {1.f, 1.f}},
}};
constexpr std::array<std::uint16_t, 6> sampled_quad_indices = {{0, 1, 2, 0, 2, 3}};
constexpr GeometrySlice sampled_quad_slice = {0, 4, 0, 6};
constexpr xray::render::r5::GeometryBounds sampled_quad_bounds = {
    {0.f, 0.f, 0.f}, 0.7071068f, {-0.5f, -0.5f, 0.f}, {0.5f, 0.5f, 0.f}};

Matrix4x4 snapshot_matrix(const Fmatrix& matrix) noexcept
{
    Matrix4x4 result;
    for (u32 row = 0; row != 4; ++row)
    {
        for (u32 column = 0; column != 4; ++column)
            result.elements[row * 4 + column] = matrix.m[row][column];
    }
    return result;
}

Fmatrix restore_matrix(const Matrix4x4& matrix) noexcept
{
    Fmatrix result;
    for (u32 row = 0; row != 4; ++row)
    {
        for (u32 column = 0; column != 4; ++column)
            result.m[row][column] = matrix.elements[row * 4 + column];
    }
    return result;
}

struct R4GeometryOptimizationTier
{
    float maximum_volume;
    float maximum_distance;
};

// R4 defaults r__optimize_static_geom and r__optimize_dynamic_geom to level 2.
// Preserve those established cutoffs until R5 exposes the matching console
// controls.
constexpr std::array<R4GeometryOptimizationTier, 5> r4_default_static_optimization = {{
    {25.f, 50.f},
    {200.f, 150.f},
    {1000.f, 200.f},
    {2500.f, 300.f},
    {7000.f, 400.f},
}};
constexpr std::array<R4GeometryOptimizationTier, 3> r4_default_dynamic_optimization = {{
    {1.f, 40.f},
    {4.f, 100.f},
    {4000.f, 200.f},
}};

bool r4_default_geometry_is_valuable(const vis_data& visibility, u32 visual_type,
    const Matrix4x4& model, bool is_static) noexcept
{
    if (is_static &&
        (visual_type == MT_LOD || visual_type == MT_TREE_PM || visual_type == MT_TREE_ST))
    {
        return true;
    }

    Fvector center = visibility.sphere.P;
    if (!is_static)
        restore_matrix(model).transform_tiny(center, visibility.sphere.P);

    const float fov = std::isfinite(Device.fFOV) && Device.fFOV > EPS_S ? Device.fFOV : 67.f;
    const float adjusted_distance = Device.vCameraPosition.distance_to(center) * (fov / 67.f);
    const float sphere_volume = visibility.sphere.volume();
    const auto rejected_by = [sphere_volume, adjusted_distance](const auto& tiers)
    {
        return std::any_of(
            tiers.begin(), tiers.end(),
            [sphere_volume, adjusted_distance](const R4GeometryOptimizationTier& tier)
            {
                return sphere_volume < tier.maximum_volume &&
                       adjusted_distance > tier.maximum_distance;
            });
    };
    if (is_static)
    {
        return !rejected_by(r4_default_static_optimization);
    }
    return !rejected_by(r4_default_dynamic_optimization);
}

Fmatrix engine_mvp(const Matrix4x4& model, const Fmatrix& view, const Fmatrix& projection) noexcept
{
    Fmatrix model_view;
    model_view.mul(view, restore_matrix(model));

    Fmatrix result;
    result.mul(projection, model_view);
    return result;
}

Matrix4x4 to_vulkan_r4_mvp(const Matrix4x4& model, const Fmatrix& view,
    const Fmatrix& projection) noexcept
{
    Fmatrix result = engine_mvp(model, view, projection);
    // The deferred R4 HLSL path is serialized separately below for its
    // OpVectorTimesMatrix ABI. Negate output column 1; negating row 1 instead
    // reflects world Y and makes terrain move opposite to camera pitch.
    for (u32 row = 0; row != 4; ++row)
        result.m[row][1] = -result.m[row][1];
    return snapshot_matrix(result);
}

Matrix4x4 to_vulkan_glsl_mvp(const Matrix4x4& model, const Fmatrix& view,
    const Fmatrix& projection) noexcept
{
    Fmatrix result = engine_mvp(model, view, projection);
    // GLSL consumes the row-major engine bytes as a column-major mat4 and
    // executes matrix * vector. Negating engine column 1 therefore negates
    // clip-space Y without reflecting the input/world Y axis.
    for (u32 row = 0; row != 4; ++row)
        result.m[row][1] = -result.m[row][1];
    return snapshot_matrix(result);
}

void store_r4_matrix_4x4(const Matrix4x4& matrix, float (&destination)[16]) noexcept
{
    // Match R4's CBackend constant upload: canonical HLSL is lowered to
    // OpVectorTimesMatrix, so each host vector contains one engine column.
    for (u32 row = 0; row != 4; ++row)
    {
        for (u32 column = 0; column != 4; ++column)
            destination[row * 4 + column] = matrix.elements[column * 4 + row];
    }
}

void store_r4_matrix_3x4(const Fmatrix& matrix, float (&destination)[12]) noexcept
{
    xray::render::r5::r4_pack_matrix_3x4(&matrix.m[0][0], destination);
}

xray::render::r5::DeferredStaticTransformBlock deferred_static_transforms(
    const Matrix4x4& model, const Fmatrix& view, const Fmatrix& projection) noexcept
{
    xray::render::r5::DeferredStaticTransformBlock result;
    const Matrix4x4 wvp = to_vulkan_r4_mvp(model, view, projection);
    store_r4_matrix_4x4(wvp, result.world_view_projection);
    const Fmatrix world = restore_matrix(model);
    Fmatrix world_view;
    world_view.mul(view, world);
    store_r4_matrix_3x4(world_view, result.world_view);
    store_r4_matrix_3x4(world, result.world);
    std::fill(std::begin(result.material), std::end(result.material), 1.0f);
    std::fill(std::begin(result.hemi_cube_positive_faces),
        std::end(result.hemi_cube_positive_faces), 1.0f);
    std::fill(std::begin(result.hemi_cube_negative_faces),
        std::end(result.hemi_cube_negative_faces), 1.0f);
    result.detail_parameters[0] = 1.0f;
    result.detail_parameters[1] = 1.0f;
    return result;
}

void update_frame_environment(
    const CEnvironment* environment, xray::render::r5::FrameEnvironment& result) noexcept
{
    result.sun_direction[0] = 0.f;
    result.sun_direction[1] = -1.f;
    result.sun_direction[2] = 0.f;
    std::fill(std::begin(result.sun_color), std::end(result.sun_color), 0.f);
    std::fill(std::begin(result.ambient), std::end(result.ambient), 0.f);
    std::fill(std::begin(result.hemi_color), std::end(result.hemi_color), 0.f);
    std::fill(std::begin(result.fog_color), std::end(result.fog_color), 0.f);
    std::fill(std::begin(result.sky_color), std::end(result.sky_color), 0.f);
    std::fill(std::begin(result.clouds_color), std::end(result.clouds_color), 0.f);
    std::fill(std::begin(result.rain_color), std::end(result.rain_color), 0.f);
    result.rain_density = 0.f;
    result.fog_density = 0.f;
    result.fog_near = 0.f;
    result.fog_far = 0.f;
    result.fog_distance = 0.f;
    result.far_plane = 1000.f;
    result.sky_rotation = 0.f;
    result.wind_velocity = 0.f;
    result.wind_direction = 0.f;
    result.volumetric_intensity_factor = 1.f;
    result.volumetric_distance_factor = 1.f;
    result.sky_texture.clear();
    result.sky_textures[0].clear();
    result.sky_textures[1].clear();
    result.cloud_textures[0].clear();
    result.cloud_textures[1].clear();
    result.environment_textures[0].clear();
    result.environment_textures[1].clear();
    result.environment_weight = 0.f;
    const CEnvDescriptorMixer* source = environment ? environment->CurrentEnv : nullptr;
    if (!source)
        return;
    std::copy_n(&source->sun_dir.x, 3, result.sun_direction);
    std::copy_n(&source->sun_color.x, 3, result.sun_color);
    std::copy_n(&source->ambient.x, 3, result.ambient);
    std::copy_n(&source->hemi_color.x, 4, result.hemi_color);
    std::copy_n(&source->fog_color.x, 3, result.fog_color);
    std::copy_n(&source->sky_color.x, 3, result.sky_color);
    std::copy_n(&source->clouds_color.x, 4, result.clouds_color);
    std::copy_n(&source->rain_color.x, 3, result.rain_color);
    result.rain_density = std::clamp(source->rain_density, 0.f, 1.f);
    result.water_intensity = source->m_fWaterIntensity;
    result.sun_shafts_intensity = source->m_fSunShaftsIntensity;
    result.fog_density = source->fog_density;
    result.fog_near = source->fog_near;
    result.fog_far = source->fog_far;
    result.fog_distance = source->fog_distance;
    result.far_plane = source->far_plane;
    result.sky_rotation = source->sky_rotation;
    result.wind_velocity = source->wind_velocity;
    result.wind_direction = source->wind_direction;
    result.volumetric_intensity_factor = source->volumetric_intensity_factor;
    result.volumetric_distance_factor = source->volumetric_distance_factor;
    const LPCSTR sky_texture = source->sky_texture_name.c_str();
    result.sky_texture = sky_texture ? sky_texture : "";
    for (std::size_t index = 0; index != 2; ++index)
    {
        const CEnvDescriptor* descriptor = environment ? environment->Current[index] : nullptr;
        const LPCSTR sky = descriptor ? descriptor->sky_texture_name.c_str() : nullptr;
        const LPCSTR cloud = descriptor ? descriptor->clouds_texture_name.c_str() : nullptr;
        const LPCSTR texture = descriptor ? descriptor->sky_texture_env_name.c_str() : nullptr;
        result.sky_textures[index] = sky ? sky : "";
        result.cloud_textures[index] = cloud ? cloud : "";
        result.environment_textures[index] = texture ? texture : "";
    }
    result.environment_weight = std::clamp(source->weight, 0.f, 1.f);
}

R4StaticGlobalsBlock tree_static_globals(
    const Fmatrix& view, const Fmatrix& projection,
    const xray::render::r5::FrameEnvironment& environment) noexcept
{
    R4StaticGlobalsBlock result;
    store_r4_matrix_3x4(view, result.view);
    Fmatrix inverse_view;
    inverse_view.invert(view);
    store_r4_matrix_3x4(inverse_view, result.inverse_view);
    store_r4_matrix_4x4(snapshot_matrix(projection), result.projection);
    Matrix4x4 identity = {};
    identity.elements[0] = 1.f;
    identity.elements[5] = 1.f;
    identity.elements[10] = 1.f;
    identity.elements[15] = 1.f;
    store_r4_matrix_4x4(to_vulkan_r4_mvp(identity, view, projection), result.view_projection);
    std::copy_n(environment.fog_color, 3, result.tail[3]);
    result.tail[3][3] = environment.fog_density;
    const float fog_range = std::max(environment.fog_far - environment.fog_near, EPS_S);
    const float inverse_fog_range = 1.f / fog_range;
    result.tail[2][0] = -environment.fog_near * inverse_fog_range;
    result.tail[2][1] = environment.fog_near;
    result.tail[2][2] = environment.fog_far;
    result.tail[2][3] = inverse_fog_range;
    constexpr float minimum_ambient = .001f;
    constexpr float r4_ambient_luminance_scale = 1.f;
    const float ambient_scale =
        2.f * (r4_ambient_luminance_scale + g_pGamePersistent->nv_shader_data.lum_factor);
    for (std::size_t component = 0; component != 3; ++component)
    {
        result.tail[4][component] =
            std::max(environment.ambient[component] * ambient_scale, minimum_ambient);
    }
    result.tail[4][3] = 1.f;
    std::copy_n(environment.sun_color, 3, result.tail[5]);
    std::copy_n(environment.sun_direction, 3, result.tail[6]);
    std::copy_n(environment.hemi_color, 4, result.tail[7]);
    result.tail[8][0] = Device.vCameraPosition.x;
    result.tail[8][1] = Device.vCameraPosition.y;
    result.tail[8][2] = Device.vCameraPosition.z;
    const float vertical_tangent = -std::tan(deg2rad(Device.fFOV * .5f));
    const float horizontal_tangent = -vertical_tangent / Device.fASPECT;
    result.tail[9][0] = horizontal_tangent;
    result.tail[9][1] = vertical_tangent;
    result.tail[9][2] =
        2.f * horizontal_tangent / static_cast<float>(std::max<u32>(Device.dwWidth, 1u));
    result.tail[9][3] =
        2.f * vertical_tangent / static_cast<float>(std::max<u32>(Device.dwHeight, 1u));
    result.tail[10][0] = static_cast<float>(std::max<u32>(Device.dwWidth, 1u));
    result.tail[10][1] = static_cast<float>(std::max<u32>(Device.dwHeight, 1u));
    result.tail[10][2] = 1.f / result.tail[10][0];
    result.tail[10][3] = 1.f / result.tail[10][1];
    Fvector sun_direction = {environment.sun_direction[0], environment.sun_direction[1],
        environment.sun_direction[2]};
    view.transform_dir(sun_direction);
    sun_direction.normalize_safe();
    result.tail[11][0] = sun_direction.x;
    result.tail[11][1] = sun_direction.y;
    result.tail[11][2] = sun_direction.z;
    result.tail[14][0] = ps_r2_img_exposure;
    result.tail[14][1] = ps_r2_img_gamma;
    result.tail[14][2] = ps_r2_img_saturation;
    result.tail[14][3] = 1.f;
    result.tail[15][0] = ps_r2_img_cg.x;
    result.tail[15][1] = ps_r2_img_cg.y;
    result.tail[15][2] = ps_r2_img_cg.z;
    result.tail[15][3] = 1.f;
    return result;
}

CombineGlobalsBlock combine_globals(const xray::render::r5::FrameEnvironment& environment) noexcept
{
    CombineGlobalsBlock result;
    constexpr float r4_hemisphere_luminance_scale = 1.f;
    for (std::size_t component = 0; component != 3; ++component)
    {
        result.environment_color[component] =
            environment.hemi_color[component] * (4.f * r4_hemisphere_luminance_scale);
    }
    result.environment_color[3] = environment.environment_weight;
    constexpr float reference_fov = 67.5f;
    const float fov_scale = std::tan(deg2rad(reference_fov * .5f)) /
                            std::max(std::tan(deg2rad(Device.fFOV * .5f)), EPS_S);
    result.ssao_noise_tile_factor = 2.f * fov_scale;
    result.ssao_kernel_size = 150.f * fov_scale;
    return result;
}

PostCombineGlobalsBlock post_combine_globals() noexcept
{
    PostCombineGlobalsBlock result;
    result.vignette_control[0] = ps_vignette_control.x;
    result.vignette_control[1] = ps_vignette_control.y;
    result.vignette_control[2] = ps_vignette_control.z;
    result.vignette_control[3] = ps_vignette_control.w;
    result.tonemap_a = ps_r2_tnmp_a;
    result.tonemap_b = ps_r2_tnmp_b;
    result.tonemap_c = ps_r2_tnmp_c;
    result.tonemap_d = ps_r2_tnmp_d;
    result.tonemap_e = ps_r2_tnmp_e;
    result.tonemap_f = ps_r2_tnmp_f;
    result.tonemap_w = ps_r2_tnmp_w;
    result.tonemap_exposure = ps_r2_tnmp_exposure;
    result.tonemap_gamma = ps_r2_tnmp_gamma;
    result.tonemap_enabled = ps_r2_tnmp_onoff;
    return result;
}

TreeConstantsBlock tree_constants(const Fmatrix& transform, const std::array<float, 5>& color_scale,
    const std::array<float, 5>& color_bias, const Fmatrix& view,
    const Fvector4& wind, const Fvector4& wave) noexcept
{
    TreeConstantsBlock result;
    store_r4_matrix_3x4(transform, result.transform);
    Fmatrix view_transform;
    view_transform.mul_43(view, transform);
    store_r4_matrix_3x4(view_transform, result.view_transform);
    result.constants[0] = 1.f / 2048.f;
    result.constants[1] = 1.f / 2048.f;
    const float scale_bias_correction = ps_r__Tree_SBC * 1.3333f;
    for (std::size_t component = 0; component != 4; ++component)
    {
        result.color_scale[component] = scale_bias_correction * color_scale[component];
        result.color_bias[component] = scale_bias_correction * color_bias[component];
    }
    std::memcpy(result.wind, &wind, sizeof(wind));
    std::memcpy(result.wave, &wave, sizeof(wave));
    result.sun[0] = scale_bias_correction * color_scale[4];
    result.sun[1] = scale_bias_correction * color_bias[4];
    return result;
}

float r4_diffuse_to_specular(const float (&color)[4]) noexcept
{
    if (ps_ssfx_gloss_method == 0)
    {
        const float value = (color[0] + color[1] + color[2]) / 3.f;
        return ps_r2_gloss_min +
               ps_r2_gloss_factor * (value < 1.f ? std::pow(value, 2.f / 3.f) : value);
    }
    return ps_ssfx_gloss_minmax.x +
           std::clamp(ps_ssfx_gloss_minmax.y - ps_ssfx_gloss_minmax.x, 0.f, 1.f) *
               ps_ssfx_gloss_factor;
}

Fmatrix point_light_model(const xray::render::r5::FrameLight& light) noexcept
{
    Fmatrix scale;
    scale.scale(light.range, light.range, light.range);
    Fmatrix transform;
    transform.identity();
    transform.c.set(light.position[0], light.position[1], light.position[2]);
    Fmatrix result;
    result.mul_43(transform, scale);
    return result;
}

Fmatrix spot_light_model(const xray::render::r5::FrameLight& light) noexcept
{
    Fvector direction = {light.direction[0], light.direction[1], light.direction[2]};
    const float direction_magnitude = direction.magnitude();
    if (_valid(direction_magnitude) && direction_magnitude > EPS_S)
        direction.div(direction_magnitude);
    else
        direction.set(0.f, 0.f, 1.f);
    Fvector right;
    Fvector up;
    const Fvector specified_right = {light.right[0], light.right[1], light.right[2]};
    if (specified_right.square_magnitude() > EPS)
    {
        right = specified_right;
        right.normalize();
        up.crossproduct(direction, right);
        up.normalize();
        right.crossproduct(up, direction);
        right.normalize();
    }
    else
    {
        up.set(0.f, 1.f, 0.f);
        if (_abs(up.dotproduct(direction)) > .99f)
            up.set(0.f, 0.f, 1.f);
        right.crossproduct(up, direction);
        right.normalize();
        up.crossproduct(direction, right);
        up.normalize();
    }
    Fmatrix rotation;
    rotation.i = right;
    rotation._14 = 0.f;
    rotation.j = up;
    rotation._24 = 0.f;
    rotation.k = direction;
    rotation._34 = 0.f;
    rotation.c.set(light.position[0], light.position[1], light.position[2]);
    rotation._44 = 1.f;
    const float radius = 2.f * light.range * std::tan(light.cone * .5f);
    Fmatrix scale;
    scale.scale(radius, radius, light.range);
    Fmatrix result;
    result.mul_43(rotation, scale);
    return result;
}

LightVolumeGlobalsBlock light_volume_globals(const Matrix4x4& model, const Fmatrix& view,
    const Fmatrix& projection) noexcept
{
    Fmatrix world_view;
    world_view.mul(view, restore_matrix(model));
    Fmatrix world_view_projection;
    world_view_projection.mul(projection, world_view);
    const Fmatrix texel_adjust = {
        0.5f,
        0.f,
        0.f,
        0.f,
        0.f,
        -0.5f,
        0.f,
        0.f,
        0.f,
        0.f,
        1.f,
        0.f,
        0.5f,
        0.5f,
        0.f,
        1.f,
    };
    Fmatrix texgen;
    texgen.mul(texel_adjust, world_view_projection);
    LightVolumeGlobalsBlock result;
    store_r4_matrix_4x4(snapshot_matrix(texgen), result.texgen);
    return result;
}

void spot_light_view_projection(const xray::render::r5::FrameLight& light, Fmatrix& light_view,
    Fmatrix& light_projection) noexcept
{
    Fvector direction = {light.direction[0], light.direction[1], light.direction[2]};
    const float direction_magnitude = direction.magnitude();
    if (_valid(direction_magnitude) && direction_magnitude > EPS_S)
        direction.div(direction_magnitude);
    else
        direction.set(0.f, 0.f, 1.f);
    Fvector up;
    const Fvector specified_right = {light.right[0], light.right[1], light.right[2]};
    if (specified_right.square_magnitude() > EPS)
    {
        Fvector right = specified_right;
        right.normalize();
        up.crossproduct(direction, right);
        up.normalize();
    }
    else
    {
        up.set(0.f, 1.f, 0.f);
        if (_abs(up.dotproduct(direction)) > .99f)
            up.set(0.f, 0.f, 1.f);
        Fvector right;
        right.crossproduct(up, direction);
        right.normalize();
        up.crossproduct(direction, right);
        up.normalize();
    }
    const Fvector position = {light.position[0], light.position[1], light.position[2]};
    light_view.build_camera_dir(position, direction, up);
    light_projection.build_projection(light.cone + 0.0610865f, 1.f, light.virtual_size,
        light.range + EPS_S);
}

SpotLightGlobalsBlock spot_light_globals(
    const xray::render::r5::FrameLight& light, const Fmatrix& inverse_view,
    const xray::render::r5::SpotShadowTile* shadow_tile) noexcept
{
    Fmatrix light_view;
    Fmatrix light_projection;
    spot_light_view_projection(light, light_view, light_projection);
    constexpr float atlas_extent = static_cast<float>(xray::render::r5::R5SpotShadowAtlasExtent);
    constexpr float texel_offset = .5f / atlas_extent;
    const float view_dimension =
        shadow_tile ? static_cast<float>(shadow_tile->size - 2) / atlas_extent : 1.f;
    const float view_x = shadow_tile ? static_cast<float>(shadow_tile->x + 1) / atlas_extent : 0.f;
    const float view_y = shadow_tile ? static_cast<float>(shadow_tile->y + 1) / atlas_extent : 0.f;
    const Fmatrix shadow_adjust = {
        view_dimension * .5f,
        0.f,
        0.f,
        0.f,
        0.f,
        -view_dimension * .5f,
        0.f,
        0.f,
        0.f,
        0.f,
        ps_r2_ls_depth_scale,
        0.f,
        view_dimension * .5f + view_x + texel_offset,
        view_dimension * .5f + view_y + texel_offset,
        ps_r2_ls_depth_bias,
        1.f,
    };
    const Fmatrix lightmap_adjust = {
        .5f,
        0.f,
        0.f,
        0.f,
        0.f,
        -.5f,
        0.f,
        0.f,
        0.f,
        0.f,
        ps_r2_ls_depth_scale,
        0.f,
        .5f + texel_offset,
        .5f + texel_offset,
        ps_r2_ls_depth_bias,
        1.f,
    };
    Fmatrix adjusted_projection;
    adjusted_projection.mul(shadow_adjust, light_projection);
    Fmatrix view_to_light;
    view_to_light.mul(light_view, inverse_view);
    Fmatrix shadow = view_to_light;
    shadow.mulA_44(adjusted_projection);
    adjusted_projection.mul(lightmap_adjust, light_projection);
    Fmatrix lightmap = view_to_light;
    lightmap.mulA_44(adjusted_projection);

    SpotLightGlobalsBlock result;
    store_r4_matrix_4x4(snapshot_matrix(shadow), result.shadow);
    result.lightmap[0][0] = lightmap._11;
    result.lightmap[0][1] = lightmap._21;
    result.lightmap[0][2] = lightmap._31;
    result.lightmap[0][3] = lightmap._41;
    result.lightmap[1][0] = lightmap._12;
    result.lightmap[1][1] = lightmap._22;
    result.lightmap[1][2] = lightmap._32;
    result.lightmap[1][3] = lightmap._42;
    return result;
}

DynamicLightBlock dynamic_light(const xray::render::r5::FrameLight& light,
    const Fmatrix& view) noexcept
{
    DynamicLightBlock result;
    std::copy_n(light.color, 3, result.color);
    result.color[3] = r4_diffuse_to_specular(light.color);
    Fvector position = {light.position[0], light.position[1], light.position[2]};
    view.transform_tiny(position);
    result.position[0] = position.x;
    result.position[1] = position.y;
    result.position[2] = position.z;
    const float attenuation_range = light.range * 0.95f;
    result.position[3] = 1.f / (attenuation_range * attenuation_range);
    Fvector direction = {light.direction[0], light.direction[1], light.direction[2]};
    view.transform_dir(direction);
    direction.normalize_safe();
    result.direction[0] = direction.x;
    result.direction[1] = direction.y;
    result.direction[2] = direction.z;
    return result;
}

DynamicLightBlock sun_dynamic_light(const xray::render::r5::FrameEnvironment& environment,
    const Fmatrix& view) noexcept
{
    DynamicLightBlock result;
    std::copy_n(environment.sun_color, 3, result.color);
    const float color[4] = {
        environment.sun_color[0],
        environment.sun_color[1],
        environment.sun_color[2],
        1.f,
    };
    result.color[3] = r4_diffuse_to_specular(color);
    Fvector direction = {
        environment.sun_direction[0],
        environment.sun_direction[1],
        environment.sun_direction[2],
    };
    view.transform_dir(direction);
    direction.normalize_safe();
    result.direction[0] = direction.x;
    result.direction[1] = direction.y;
    result.direction[2] = direction.z;
    return result;
}

DeferredStaticTransformBlock sun_transforms() noexcept
{
    Matrix4x4 identity = {};
    identity.elements[0] = 1.f;
    identity.elements[5] = 1.f;
    identity.elements[10] = 1.f;
    identity.elements[15] = 1.f;
    Fmatrix identity_view;
    identity_view.identity();
    Fmatrix identity_projection;
    identity_projection.identity();
    return deferred_static_transforms(identity, identity_view, identity_projection);
}

LightVolumeGlobalsBlock sun_vertex_globals() noexcept
{
    Matrix4x4 identity = {};
    identity.elements[0] = 1.f;
    identity.elements[5] = 1.f;
    identity.elements[10] = 1.f;
    identity.elements[15] = 1.f;
    Fmatrix identity_view;
    identity_view.identity();
    Fmatrix identity_projection;
    identity_projection.identity();
    return light_volume_globals(identity, identity_view, identity_projection);
}

void sun_shadow_view_projection(const xray::render::r5::FrameEnvironment& environment,
    Fmatrix& light_view, Fmatrix& light_projection) noexcept
{
    constexpr float cascade_size = 20.f;
    Fvector direction = {
        environment.sun_direction[0],
        environment.sun_direction[1],
        environment.sun_direction[2],
    };
    const float direction_magnitude = direction.magnitude();
    if (_valid(direction_magnitude) && direction_magnitude > EPS_S)
        direction.div(direction_magnitude);
    else
        direction.set(0.f, -1.f, 0.f);
    Fvector center;
    center.mad(Device.vCameraPosition, Device.vCameraDirection, cascade_size * .5f);
    Fvector position;
    position.mad(center, direction, -(cascade_size + 100.f));
    Fvector up = {0.f, 1.f, 0.f};
    if (_abs(up.dotproduct(direction)) > .99f)
        up.set(0.f, 0.f, 1.f);
    light_view.build_camera_dir(position, direction, up);
    light_projection.build_projection_ortho(cascade_size, cascade_size, .1f,
        cascade_size * 2.f + 200.f);
}

SunLightGlobalsBlock sun_light_globals(const Fmatrix& light_view, const Fmatrix& light_projection,
    const Fmatrix& inverse_view) noexcept
{
    constexpr float shadow_map_extent =
        static_cast<float>(xray::render::r5::R5SpotShadowAtlasExtent);
    const float texel_offset = .5f / shadow_map_extent;
    constexpr float cascade_bias = -20.f * .0000025f;
    const Fmatrix texel_adjust = {
        .5f,
        0.f,
        0.f,
        0.f,
        0.f,
        .5f,
        0.f,
        0.f,
        0.f,
        0.f,
        1.f,
        0.f,
        .5f + texel_offset,
        .5f + texel_offset,
        cascade_bias,
        1.f,
    };
    Fmatrix light_transform;
    light_transform.mul(light_projection, light_view);
    // Shadow casters use the Vulkan-adjusted R4 clip transform. Apply the
    // same adjustment to receiver coordinates before mapping them into the
    // positive-height Vulkan shadow viewport.
    for (u32 row = 0; row != 4; ++row)
        light_transform.m[row][1] = -light_transform.m[row][1];
    Fmatrix adjusted;
    adjusted.mul(texel_adjust, light_transform);
    Fmatrix shadow;
    shadow.mul(adjusted, inverse_view);
    SunLightGlobalsBlock result;
    result.sunmask[0] = 1.f;
    result.sunmask[5] = 1.f;
    result.sunmask[10] = 1.f;
    store_r4_matrix_4x4(snapshot_matrix(shadow), result.shadow);
    return result;
}

xray::render::r5::GeometryBounds ogf_bounds(const ogf_header& header) noexcept
{
    return {{header.bs.c.x, header.bs.c.y, header.bs.c.z},
        header.bs.r,
        {header.bb.min.x, header.bb.min.y, header.bb.min.z},
        {header.bb.max.x, header.bb.max.y, header.bb.max.z}};
}

bool is_skeletal_visual_type(u32 type) noexcept
{
    return type == MT_SKELETON_ANIM || type == MT_SKELETON_GEOMDEF_PM ||
           type == MT_SKELETON_GEOMDEF_ST || type == MT_SKELETON_RIGID;
}

u32 identity_color(LPCSTR shader, LPCSTR texture) noexcept
{
    u32 hash = 2166136261u;
    const auto add = [&hash](LPCSTR text) noexcept
    {
        if (!text)
            return;
        while (*text)
        {
            hash ^= static_cast<u8>(*text++);
            hash *= 16777619u;
        }
    };
    add(shader);
    add(texture);
    return rgba8(64u + (hash & 0x7fu), 64u + ((hash >> 8) & 0x7fu), 64u + ((hash >> 16) & 0x7fu));
}

bool canonical_world_name(LPCSTR identity, std::string& result, bool strip_extension) noexcept
{
    result.clear();
    if (!identity || !identity[0])
        return false;
    try
    {
        const std::size_t length = std::strlen(identity);
        if (length == 0 || length > sizeof(string_path) - 8 || identity[0] == '/' ||
            identity[0] == '\\')
            return false;
        result.reserve(length);
        bool segment_start = true;
        std::size_t segment_offset = 0;
        for (std::size_t index = 0; index < length; ++index)
        {
            const unsigned char raw = static_cast<unsigned char>(identity[index]);
            if (raw < 0x20u || raw == 0x7fu || raw == ':')
                return false;
            const char value = raw == '/'
                                   ? '\\'
                                   : (raw >= 'A' && raw <= 'Z' ? static_cast<char>(raw - 'A' + 'a')
                                                               : static_cast<char>(raw));
            if (value == '\\')
            {
                if (segment_start)
                    return false;
                const std::size_t segment_length = result.size() - segment_offset;
                if ((segment_length == 1 && result[segment_offset] == '.') ||
                    (segment_length == 2 && result[segment_offset] == '.' &&
                        result[segment_offset + 1] == '.'))
                {
                    return false;
                }
                result.push_back(value);
                segment_start = true;
                segment_offset = result.size();
            }
            else
            {
                result.push_back(value);
                segment_start = false;
            }
        }
        if (segment_start)
            return false;
        if (strip_extension)
        {
            static constexpr std::array<std::string_view, 5> texture_extensions = {
                ".dds", ".tga", ".bmp", ".ogm", ".gif"};
            for (const std::string_view extension : texture_extensions)
            {
                if (result.size() >= extension.size() &&
                    result.compare(result.size() - extension.size(), extension.size(), extension) == 0)
                {
                    result.resize(result.size() - extension.size());
                    break;
                }
            }
        }
        return !result.empty() && result.back() != '\\';
    }
    catch (...)
    {
        result.clear();
        return false;
    }
}

bool r4_emissive_recipe(std::string_view shader, R4EmissiveRecipe& recipe) noexcept
{
    if (shader == "models\\selflight")
    {
        recipe = R4EmissiveRecipe::Constant;
        return true;
    }
    if (shader == "models\\selflight_det")
    {
        recipe = R4EmissiveRecipe::Pda;
        return true;
    }
    if (shader == "models\\selflightl")
    {
        recipe = R4EmissiveRecipe::Luma;
        return true;
    }
    return false;
}

// Output of R4's accum_emissive, accum_emissivel and accum_emissive_det.
float r4_emissive_light(R4EmissiveRecipe recipe) noexcept
{
    switch (recipe)
    {
    case R4EmissiveRecipe::Constant: return 16.f;
    case R4EmissiveRecipe::Luma: return 1.f;
    case R4EmissiveRecipe::Pda: return -1.f;
    }
    return 0.f;
}

bool r4_forward_only_placeholder(
    std::string_view shader, std::string_view texture) noexcept
{
    const std::size_t separator = texture.find_last_of("\\/");
    const std::string_view basename = separator == std::string_view::npos
        ? texture : texture.substr(separator + 1);
    return shader == "effects\\glow" ||
        basename.find("glow_trans") != std::string_view::npos;
}

bool canonical_model_name(LPCSTR identity, std::string& result) noexcept
{
    if (!canonical_world_name(identity, result, false))
        return false;
    if (result.size() > 4 && result.compare(result.size() - 4, 4, ".ogf") == 0)
        result.resize(result.size() - 4);
    return !result.empty();
}

bool resolve_world_texture_path(const std::string& canonical_name, string_path& resolved_path,
    bool& level_local) noexcept
{
    static constexpr LPCSTR aliases[] = {"$level$", "$game_textures$"};
    resolved_path[0] = 0;
    for (std::size_t index = 0; index < 2; ++index)
    {
        if (!FS.exist(resolved_path, aliases[index], canonical_name.c_str(), ".dds"))
            continue;
        level_local = index == 0;
        return true;
    }
    level_local = false;
    return false;
}

std::string lower_texture_path(std::string path)
{
    std::ranges::transform(path, path.begin(), [](unsigned char value) {
        return value == '/' ? '\\' : static_cast<char>(std::tolower(value));
    });
    return path;
}

bool read_world_texture_bytes(LPCSTR resolved_path, std::vector<std::byte>& bytes) noexcept
{
    IReader* reader = resolved_path && resolved_path[0] ? FS.r_open(resolved_path) : nullptr;
    if (!reader)
        return false;
    try
    {
        bytes.resize(reader->length());
        if (!bytes.empty())
            std::memcpy(bytes.data(), reader->pointer(), bytes.size());
        FS.r_close(reader);
        return true;
    }
    catch (...)
    {
        FS.r_close(reader);
        bytes.clear();
        return false;
    }
}

// What R4 reads from the .thm file beside a texture. See CTextureDescrMngr.
struct R4TextureDescription
{
    // Material id plus blend weight.
    float material = 1.f;
    // Empty without a bump map.
    std::string bump;
    // Empty unless the flags ask for a detail texture.
    std::string detail;
    float detail_scale = 0.f;
    bool detail_bump = false;
};

R4TextureDescription read_r4_texture_description(const std::string& canonical_name) noexcept
{
    R4TextureDescription result;
    string_path resolved_path;
    resolved_path[0] = 0;
    if (!FS.exist(resolved_path, "$level$", canonical_name.c_str(), ".thm") &&
        !FS.exist(resolved_path, "$game_textures$", canonical_name.c_str(), ".thm"))
        return result;
    IReader* reader = FS.r_open(resolved_path);
    if (!reader)
        return result;
    try
    {
        u32 type = STextureParams::ttImage;
        if (reader->find_chunk(THM_CHUNK_TEXTURE_TYPE) >= sizeof(u32))
            type = reader->r_u32();
        if (type == STextureParams::ttImage || type == STextureParams::ttTerrain ||
            type == STextureParams::ttNormalMap)
        {
            Flags32 flags = {};
            if (reader->find_chunk(THM_CHUNK_TEXTUREPARAM) >= 2 * sizeof(u32))
            {
                reader->r_u32(); // format
                flags.assign(reader->r_u32());
            }
            xr_string name;
            if (reader->find_chunk(THM_CHUNK_DETAIL_EXT) > sizeof(float))
            {
                reader->r_stringZ(name);
                const float scale = reader->r_float();
                if (std::isfinite(scale) && scale > 0.f)
                {
                    result.detail_scale = scale;
                    if (flags.is_any(STextureParams::flDiffuseDetail | STextureParams::flBumpDetail))
                        result.detail = name.c_str();
                    result.detail_bump = flags.is(STextureParams::flBumpDetail);
                }
            }
            if (reader->find_chunk(THM_CHUNK_MATERIAL) >= sizeof(u32) + sizeof(float))
            {
                const u32 material = reader->r_u32();
                const float weight = reader->r_float();
                const float value = static_cast<float>(material) + (material < 4 ? weight : 0.f);
                // Editors write materials 0 to 6; anything else is a damaged file.
                if (std::isfinite(value) && value >= 0.f && value < 8.f)
                    result.material = value;
            }
            if (reader->find_chunk(THM_CHUNK_BUMP) > sizeof(float) + sizeof(u32))
            {
                reader->r_float(); // virtual height
                const u32 mode = reader->r_u32();
                if (mode == STextureParams::tbmUse || mode == STextureParams::tbmUseParallax)
                {
                    name.clear();
                    reader->r_stringZ(name);
                    result.bump = name.c_str();
                }
            }
        }
    }
    catch (...)
    {
        result = {};
    }
    FS.r_close(reader);
    return result;
}

bool fvf_stride(u32 fvf, u32& stride, u32& texcoord_offset) noexcept
{
    const u32 position = fvf & D3DFVF_POSITION_MASK;
    if (position != D3DFVF_XYZ)
        return false;
    u32 result = 12;
    if (fvf & D3DFVF_NORMAL)
        result += 12;
    if (fvf & D3DFVF_PSIZE)
        result += 4;
    if (fvf & D3DFVF_DIFFUSE)
        result += 4;
    if (fvf & D3DFVF_SPECULAR)
        result += 4;
    const u32 texture_count = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    if (texture_count == 0 || texture_count > 8)
        return false;
    texcoord_offset = result;
    for (u32 index = 0; index < texture_count; ++index)
    {
        const u32 format = (fvf >> (16 + index * 2)) & 3u;
        const u32 size = format == D3DFVF_TEXTUREFORMAT1   ? 4u
                         : format == D3DFVF_TEXTUREFORMAT3 ? 12u
                         : format == D3DFVF_TEXTUREFORMAT4 ? 16u
                                                           : 8u;
        if (index == 0 && size != 8u)
            return false;
        result += size;
    }
    stride = result;
    return texcoord_offset <= stride - 8u;
}

u32 declaration_type_size(u8 type) noexcept
{
    switch (type)
    {
    case D3DDECLTYPE_FLOAT1:
        return 4;
    case D3DDECLTYPE_FLOAT2:
        return 8;
    case D3DDECLTYPE_FLOAT3:
        return 12;
    case D3DDECLTYPE_FLOAT4:
        return 16;
    case D3DDECLTYPE_D3DCOLOR:
    case D3DDECLTYPE_UBYTE4:
    case D3DDECLTYPE_UBYTE4N:
    case D3DDECLTYPE_UDEC3:
    case D3DDECLTYPE_DEC3N:
    case D3DDECLTYPE_SHORT2:
    case D3DDECLTYPE_SHORT2N:
    case D3DDECLTYPE_USHORT2N:
    case D3DDECLTYPE_FLOAT16_2:
        return 4;
    case D3DDECLTYPE_SHORT4:
    case D3DDECLTYPE_SHORT4N:
    case D3DDECLTYPE_USHORT4N:
    case D3DDECLTYPE_FLOAT16_4:
        return 8;
    default:
        return 0;
    }
}

bool declaration_position_texcoord(const std::vector<D3DVERTEXELEMENT9>& declaration, u32& stride,
    u32& position_offset, u32& texcoord_offset,
    u8& texcoord_type) noexcept
{
    stride = 0;
    bool found_position = false;
    bool found_texcoord = false;
    for (const D3DVERTEXELEMENT9& element : declaration)
    {
        if (element.Stream == 0xff)
            break;
        if (element.Stream != 0 || element.Method != D3DDECLMETHOD_DEFAULT)
            return false;
        const u32 size = declaration_type_size(element.Type);
        if (size == 0 || element.Offset > std::numeric_limits<u32>::max() - size)
            return false;
        stride = std::max(stride, static_cast<u32>(element.Offset) + size);
        if (element.Usage == D3DDECLUSAGE_POSITION && element.UsageIndex == 0)
        {
            if (found_position ||
                (element.Type != D3DDECLTYPE_FLOAT3 && element.Type != D3DDECLTYPE_FLOAT4))
                return false;
            found_position = true;
            position_offset = element.Offset;
        }
        else if (element.Usage == D3DDECLUSAGE_TEXCOORD && element.UsageIndex == 0)
        {
            if (found_texcoord ||
                (element.Type != D3DDECLTYPE_FLOAT2 && element.Type != D3DDECLTYPE_SHORT2 &&
                    element.Type != D3DDECLTYPE_SHORT4 && element.Type != D3DDECLTYPE_SHORT2N &&
                    element.Type != D3DDECLTYPE_SHORT4N))
                return false;
            found_texcoord = true;
            texcoord_offset = element.Offset;
            texcoord_type = element.Type;
        }
    }
    const u32 texcoord_size = declaration_type_size(texcoord_type);
    return found_position && found_texcoord && stride >= 12 && texcoord_size != 0 &&
           position_offset <= stride - 12 && texcoord_size <= stride &&
           texcoord_offset <= stride - texcoord_size;
}

bool declaration_deferred_static_lmh(const std::vector<D3DVERTEXELEMENT9>& declaration,
    u32 stride) noexcept
{
    struct Expected
    {
        u16 offset;
        u8 type;
        u8 usage;
        u8 usage_index;
    };
    static constexpr Expected expected[] = {
        {0, D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0},
        {12, D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_NORMAL, 0},
        {16, D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_TANGENT, 0},
        {20, D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_BINORMAL, 0},
        {24, D3DDECLTYPE_SHORT2, D3DDECLUSAGE_TEXCOORD, 0},
        {28, D3DDECLTYPE_SHORT2, D3DDECLUSAGE_TEXCOORD, 1},
    };
    if (stride != sizeof(VertexDeferredStaticLmh) ||
        declaration.size() != std::size(expected) + 1 || declaration.back().Stream != 0xff)
    {
        return false;
    }
    for (std::size_t index = 0; index < std::size(expected); ++index)
    {
        const D3DVERTEXELEMENT9& element = declaration[index];
        const Expected& contract = expected[index];
        if (element.Stream != 0 || element.Offset != contract.offset ||
            element.Type != contract.type || element.Method != D3DDECLMETHOD_DEFAULT ||
            element.Usage != contract.usage || element.UsageIndex != contract.usage_index)
        {
            return false;
        }
    }
    return true;
}

bool declaration_deferred_static_base(const std::vector<D3DVERTEXELEMENT9>& declaration, u32 stride,
    u32 position_offset, u32 texcoord_offset,
    u8 texcoord_type) noexcept
{
    if (stride != sizeof(VertexDeferredStaticLmh) || position_offset != 0 ||
        (texcoord_type != D3DDECLTYPE_SHORT2 && texcoord_type != D3DDECLTYPE_SHORT4))
    {
        return false;
    }
    bool normal = false;
    bool tangent = false;
    bool binormal = false;
    for (const D3DVERTEXELEMENT9& element : declaration)
    {
        if (element.Stream == 0xff)
            break;
        if (element.Stream != 0 || element.Method != D3DDECLMETHOD_DEFAULT)
            return false;
        if (element.Type == D3DDECLTYPE_D3DCOLOR && element.UsageIndex == 0)
        {
            normal |= element.Offset == 12 && element.Usage == D3DDECLUSAGE_NORMAL;
            tangent |= element.Offset == 16 && element.Usage == D3DDECLUSAGE_TANGENT;
            binormal |= element.Offset == 20 && element.Usage == D3DDECLUSAGE_BINORMAL;
        }
    }
    return normal && tangent && binormal && (texcoord_offset == 24 || texcoord_offset == 28);
}

// Level geometry without a lightmap carries its baked light, and the sun
// occlusion in alpha, as a vertex color.
bool declaration_vertex_color(const std::vector<D3DVERTEXELEMENT9>& declaration) noexcept
{
    constexpr u8 usage_color = 10; // D3DDECLUSAGE_COLOR; LegacyD3D9Formats.h lacks it.
    return std::any_of(declaration.begin(), declaration.end(),
        [](const D3DVERTEXELEMENT9& element)
        {
            return element.Stream == 0 && element.Offset == 24 &&
                element.Type == D3DDECLTYPE_D3DCOLOR && element.Usage == usage_color &&
                element.UsageIndex == 0;
        });
}

// Keeps the color in the lightmap coordinates, which such geometry does not
// use. r5_unpack_vertex_color in water.hlsl reads it.
void pack_level_vertex_color(const std::byte* color, VertexDeferredStaticLmh& vertex) noexcept
{
    static_assert(sizeof(vertex.lightmap_hemi) == sizeof(u32));
    std::memcpy(vertex.lightmap_hemi, color, sizeof(vertex.lightmap_hemi));
}

bool declaration_tree(const std::vector<D3DVERTEXELEMENT9>& declaration) noexcept
{
    static constexpr std::array<D3DVERTEXELEMENT9, 6> expected = {{
        {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 12, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
        {0, 16, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TANGENT, 0},
        {0, 20, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BINORMAL, 0},
        {0, 24, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END(),
    }};
    return declaration.size() == expected.size() &&
           std::equal(declaration.begin(), declaration.end(), expected.begin(),
               [](const D3DVERTEXELEMENT9& left, const D3DVERTEXELEMENT9& right)
               { return std::memcmp(&left, &right, sizeof(left)) == 0; });
}

void unsupported(const char* operation)
{
    string256 message;
    xr_sprintf(message, "R5 renderer does not support %s", operation);
    FATAL(message);
}
} // namespace

struct R5RenderInterface::Impl
{
    struct DdsPreparationJob
    {
        TextureHandle handle;
        std::string path;
        bool cube = false;
        std::uint32_t layers = 1;
        int texture_lod = 0;
        // Shared with later jobs, so it never changes once a worker can see it.
        std::shared_ptr<const std::vector<std::string>> reduced_textures;
    };
    struct DdsPreparationResult
    {
        TextureHandle handle;
        std::string path;
        xray::render::r5::R5PreparedSampledImage image;
        xray::render::r5::DdsFailure failure =
            xray::render::r5::DdsFailure::None;
        std::size_t failure_offset = 0;
        bool read_success = false;
        bool success = false;
    };
    struct MeshEntry
    {
        MeshHandle handle;
        std::size_t geometry_count = 0;
        bool release_requested = false;
    };

    struct WorldTextureEntry
    {
        std::string canonical_name;
        TextureHandle handle;
        SampledImageInfo image;
        std::uint64_t source_generation = 0;
        std::size_t material_count = 0;
    };

    struct EnvironmentTextureEntry
    {
        std::string canonical_name;
        TextureHandle handle;
    };

    struct MaterialEntry
    {
        std::shared_ptr<const SampledOpaqueMaterialRecord> record;
        std::string shader_identity;
        std::string texture_identity;
        std::string lightmap_identity;
        // Flags for an ordered stream, or 0 for the G-buffer.
        std::uint32_t ordered_flags = 0;
        bool forward_only = false;
        std::size_t texture_index = world_queue_capacity;
        std::size_t lightmap_texture_index = world_queue_capacity;
        std::array<std::size_t, R4MaterialTextureCount> auxiliary_texture_indices = {};
        std::size_t auxiliary_texture_count = 0;
        std::size_t geometry_count = 0;
        bool release_requested = false;
        bool backend_retention_released = false;
        bool backend_material_destroyed = false;
    };

    struct GeometryEntry
    {
        std::shared_ptr<const GeometryRecord> record;
        std::size_t mesh_index = world_queue_capacity;
        std::size_t material_index = world_queue_capacity;
        std::size_t visual_count = 0;
        bool pending_release = false;
    };

    struct LevelVertexBuffer
    {
        std::vector<std::byte> bytes;
        std::vector<D3DVERTEXELEMENT9> declaration;
        u32 vertex_count = 0;
        u32 shared_first_vertex = 0;
        u32 deferred_first_vertex = std::numeric_limits<u32>::max();
        u32 stride = 0;
        u32 position_offset = 0;
        u32 texcoord_offset = 0;
        u8 texcoord_type = D3DDECLTYPE_UNUSED;
        bool deferred_static_lmh = false;
        bool deferred_static_compatible = false;
        bool vertex_color = false;
    };

    struct LevelIndexBuffer
    {
        std::vector<std::uint16_t> indices;
        u32 shared_first_index = 0;
    };

    struct LevelSlideWindowItem
    {
        std::vector<FSlideWindow> windows;
    };

    struct LevelTreeMesh
    {
        u32 vertex_buffer = 0;
        u32 index_buffer = 0;
        MeshHandle mesh;
    };

    struct LevelMeshCacheEntry
    {
        u32 vertex_buffer = 0;
        u32 index_buffer = 0;
        u32 first_vertex = 0;
        u32 vertex_count = 0;
        u32 first_index = 0;
        u32 index_count = 0;
        Fmatrix tree_transform;
        bool tree_visual = false;
        bool sampled = false;
        u32 fallback_color = 0;
        MeshHandle mesh;
    };

    struct DynamicWorldGeometry
    {
        std::vector<VertexPositionColor> color_vertices;
        std::vector<VertexPositionTexcoord> sampled_vertices;
        std::vector<VertexDeferredModel> deferred_vertices;
        std::vector<std::uint32_t> indices;
        bool skeletal_scratch_in_use = false;
    };

    struct VisibleSector
    {
        R5LevelSector* sector = nullptr;
        CFrustum frustum;
    };

    struct TreeWorldSubmission
    {
        Fmatrix transform = {};
        std::array<float, 5> color_scale = {};
        std::array<float, 5> color_bias = {};
        GeometrySlice slice;
        Fvector sphere_center = {};
        float sphere_radius = 0.f;
        bool static_tree = false;
    };

    struct LodWorldSubmission
    {
        std::array<VertexLod, 4> vertices;
        std::array<xray::render::r5::R5CanonicalVertex, 4> canonical_vertices;
        std::shared_ptr<const SampledOpaqueMaterialRecord> material;
        Fvector sphere_center = {};
        float sphere_radius = 0.f;
    };

    struct DetailResource
    {
        MeshHandle mesh;
        std::shared_ptr<const SampledOpaqueMaterialRecord> material;
        std::uint32_t index_count = 0;
        Fvector sphere_center = {};
        float sphere_radius = 0.f;
    };

    struct DetailSubmission
    {
        std::uint32_t resource_index = 0;
        Matrix4x4 world;
        std::array<float, 4> bounding_sphere = {};
        std::array<float, 4> wind_and_hemi = {};
        std::array<float, 4> wave_and_phase = {};
    };

    struct ParticleSubmission
    {
        std::vector<xray::render::r5::R5CanonicalVertex> vertices;
        std::vector<std::uint32_t> indices;
        std::shared_ptr<const SampledOpaqueMaterialRecord> material;
        // Empty for an effect that only distorts the image.
        std::optional<xray::render::r5::R5DrawBlend> blend;
        bool distorts = false;
        xray::render::r5::R5OrderedDrawKey order;
    };
    struct OrderedDraw
    {
        xray::render::r5::R5OrderedDrawKey order;
        xray::render::r5::R5GameplayDrawInput input;
    };

    ParticleLibrary particle_library;

    explicit Impl(R5RenderDeviceRender& render_device) : device(render_device)
    {
        model.identity();
        view.identity();
        projection.identity();
        queued_view.identity();
        queued_projection.identity();
        queued_hud_projection.identity();
        queued_camera_projection.identity();
        previous_view.identity();
        previous_projection.identity();
        visual_indices.reserve(world_queue_capacity);
        for (std::thread& worker : dds_workers)
            worker = std::thread([this] { dds_worker_main(); });
    }

    ~Impl()
    {
        stop_dds_workers();
    }

    void dds_worker_main() noexcept
    {
        for (;;)
        {
            DdsPreparationJob job;
            {
                std::unique_lock lock(dds_mutex);
                dds_wake.wait(lock, [this] { return dds_stop || !dds_jobs.empty(); });
                if (dds_stop)
                {
                    while (!dds_jobs.empty())
                    {
                        dds_results.push_back({dds_jobs.front().handle,
                            std::move(dds_jobs.front().path)});
                        dds_jobs.pop_front();
                    }
                    return;
                }
                job = std::move(dds_jobs.front());
                dds_jobs.pop_front();
            }
            DdsPreparationResult result;
            result.handle = job.handle;
            result.path = job.path;
            std::vector<std::byte> bytes;
            if (read_world_texture_bytes(job.path.c_str(), bytes))
            {
                result.read_success = true;
                xray::render::r5::expand_dds_pixels(bytes);
                const auto parsed = xray::render::r5::parse_dds(
                    bytes.data(), bytes.size());
                if (parsed && parsed.info.cube == job.cube &&
                    parsed.info.array_layers == job.layers)
                {
                    const auto description = parsed.image_description();
                    result.image.format = description.format;
                    result.image.width = description.width;
                    result.image.height = description.height;
                    result.image.mip_levels = description.mip_levels;
                    result.image.array_layers = description.array_layers;
                    result.image.cube = description.cube;
                    result.image.data.assign(description.data,
                        description.data + description.data_size);
                    result.image.subresources.assign(description.subresources,
                        description.subresources + description.subresource_count);
                    // R4 loads cubes whole.
                    if (!job.cube)
                    {
                        xray::render::r5::r5_drop_mips(result.image,
                            xray::render::r5::r4_texture_skipped_mips(
                                lower_texture_path(job.path), job.texture_lod, *job.reduced_textures));
                    }
                    result.success = true;
                }
                else
                {
                    result.failure = parsed.failure;
                    result.failure_offset = parsed.failure_offset;
                }
            }
            {
                std::unique_lock lock(dds_mutex);
                constexpr std::size_t ReadyByteLimit = 256u * 1024u * 1024u;
                dds_wake.wait(lock, [this, &result]
                {
                    return dds_stop || !result.success ||
                        dds_ready_bytes + result.image.data.size() <= ReadyByteLimit;
                });
                if (dds_stop && result.success &&
                    dds_ready_bytes + result.image.data.size() > ReadyByteLimit)
                {
                    result.image = {};
                    result.success = false;
                }
                dds_ready_bytes += result.image.data.size();
                dds_results.push_back(std::move(result));
            }
        }
    }

    TextureHandle request_dds_sampled_image(
        LPCSTR resolved_path, bool cube, std::uint32_t layers = 1) noexcept
    {
        if (cube)
            layers = 6;
        const SampledImageInfo anticipated = {
            .format = xray::render::r5::TextureFormat::Rgba8Unorm,
            .width = 1, .height = 1, .mip_levels = 1,
            .array_layers = layers, .cube = cube};
        const TextureHandle handle = device.reserve_sampled_image(anticipated);
        if (!valid_handle_value(handle))
            return {};
        try
        {
            std::lock_guard lock(dds_mutex);
            if (dds_jobs.size() >= 8192)
            {
                device.fail_sampled_image(handle);
                return handle;
            }
            if (reduced_textures->empty() && pSettings &&
                pSettings->section_exist("reduce_lod_texture_list"))
            {
                std::vector<std::string> names;
                for (const auto& item : pSettings->r_section("reduce_lod_texture_list").Data)
                    names.push_back(lower_texture_path(item.first.c_str()));
                reduced_textures =
                    std::make_shared<const std::vector<std::string>>(std::move(names));
            }
            dds_jobs.push_back({handle, resolved_path ? resolved_path : "", cube, layers, psTextureLOD,
                reduced_textures});
        }
        catch (...)
        {
            device.fail_sampled_image(handle);
            return handle;
        }
        dds_wake.notify_one();
        return handle;
    }

    void publish_prepared_dds() noexcept
    {
        std::deque<DdsPreparationResult> ready;
        {
            std::lock_guard lock(dds_mutex);
            ready.swap(dds_results);
            dds_ready_bytes = 0;
        }
        dds_wake.notify_all();
        for (auto& result : ready)
        {
            if (result.success)
                texture_upload_bytes += result.image.data.size();
            if (!result.success)
            {
                Msg("! R5 DDS preparation failed: '%s' read=%u reason='%s' offset=%zu",
                    result.path.c_str(), result.read_success ? 1u : 0u,
                    xray::render::r5::dds_failure_string(result.failure),
                    result.failure_offset);
                FlushLog();
                device.fail_sampled_image(result.handle);
                continue;
            }
            if (!device.enqueue_sampled_image(result.handle, std::move(result.image)))
            {
                Msg("! R5 DDS enqueue failed: '%s'", result.path.c_str());
                FlushLog();
                device.fail_sampled_image(result.handle);
            }
        }
    }

    void stop_dds_workers() noexcept
    {
        {
            std::lock_guard lock(dds_mutex);
            dds_stop = true;
        }
        dds_wake.notify_all();
        for (std::thread& worker : dds_workers)
        {
            if (worker.joinable())
                worker.join();
        }
        publish_prepared_dds();
    }

    bool owns_visual_address(const R5RenderVisual* visual) const noexcept
    {
        return visual && visual_indices.find(visual) != visual_indices.end();
    }

    std::size_t acquire_visual_slot() noexcept
    {
        if (free_visual_slot_count != 0)
            return free_visual_slots[--free_visual_slot_count];
        if (next_visual_slot == visuals.size())
            return visuals.size();
        return next_visual_slot++;
    }

    void release_visual_slot(std::size_t index) noexcept
    {
        R_ASSERT(index < visuals.size() && !visuals[index]);
        R_ASSERT(free_visual_slot_count < free_visual_slots.size());
        free_visual_slots[free_visual_slot_count++] = index;
    }

    bool publish_visual(std::size_t index, std::unique_ptr<R5RenderVisual> visual) noexcept
    {
        if (index >= visuals.size() || visuals[index] || !visual)
            return false;
        R5RenderVisual* address = visual.get();
        try
        {
            if (!visual_indices.emplace(address, index).second)
                return false;
        }
        catch (...)
        {
            return false;
        }
        visuals[index] = std::move(visual);
        ++live_visual_count;
        return true;
    }

    MaterialEntry* material_entry(const SampledOpaqueMaterialRecord* record) noexcept
    {
        for (auto& entry : materials)
        {
            if (entry.record.get() == record)
                return &entry;
        }
        return nullptr;
    }

    std::size_t material_entry_index(const SampledOpaqueMaterialRecord* record) const noexcept
    {
        for (std::size_t index = 0; index < materials.size(); ++index)
        {
            if (materials[index].record.get() == record)
                return index;
        }
        return materials.size();
    }

    GeometryEntry* geometry_entry(const GeometryRecord* record) noexcept
    {
        for (auto& entry : geometries)
        {
            if (entry.record.get() == record)
                return &entry;
        }
        return nullptr;
    }

    std::size_t mesh_entry_index(MeshHandle mesh) const noexcept
    {
        for (std::size_t index = 0; index < meshes.size(); ++index)
        {
            if (meshes[index].handle == mesh)
                return index;
        }
        return meshes.size();
    }

    bool queued_geometry(const GeometryRecord* record) const noexcept
    {
        for (std::size_t index = 0; index < world_queue_size; ++index)
        {
            if (world_queue_geometry[index].get() == record)
                return true;
        }
        return false;
    }

    bool request_mesh_release_if_unused(std::size_t mesh_index) noexcept
    {
        if (mesh_index >= meshes.size() || !valid_handle_value(meshes[mesh_index].handle))
            return false;
        for (const auto& geometry : geometries)
        {
            if (geometry.record && geometry.mesh_index == mesh_index && !geometry.pending_release)
                return true;
        }
        meshes[mesh_index].release_requested = true;
        release_scan_pending = true;
        return true;
    }

    bool rollback_unpublished_geometry(const GeometryRecord* record) noexcept
    {
        GeometryEntry* entry = geometry_entry(record);
        if (!entry || !entry->record || entry->visual_count != 0 || entry->pending_release ||
            queued_geometry(record) || entry->mesh_index >= meshes.size() ||
            meshes[entry->mesh_index].handle != entry->record->mesh() ||
            meshes[entry->mesh_index].geometry_count == 0)
        {
            return false;
        }
        if (entry->material_index < materials.size() &&
            (!materials[entry->material_index].record ||
                materials[entry->material_index].geometry_count == 0 ||
                entry->record->material().get() != materials[entry->material_index].record.get()))
        {
            return false;
        }

        --meshes[entry->mesh_index].geometry_count;
        if (entry->material_index < materials.size())
        {
            MaterialEntry& material = materials[entry->material_index];
            --material.geometry_count;
            if (material.geometry_count == 0)
                material.release_requested = true;
        }
        *entry = {};
        release_scan_pending = true;
        return true;
    }

    bool release_unused_geometries() noexcept
    {
        for (auto& entry : geometries)
        {
            if (!entry.record || !entry.pending_release || entry.visual_count != 0)
            {
                continue;
            }
            if (queued_geometry(entry.record.get()))
            {
                release_scan_pending = true;
                continue;
            }
            if (entry.mesh_index >= meshes.size() ||
                meshes[entry.mesh_index].handle != entry.record->mesh() ||
                meshes[entry.mesh_index].geometry_count == 0)
            {
                return false;
            }
            if (entry.material_index < materials.size() &&
                (!materials[entry.material_index].record ||
                    materials[entry.material_index].geometry_count == 0 ||
                    entry.record->material().get() != materials[entry.material_index].record.get()))
            {
                return false;
            }

            --meshes[entry.mesh_index].geometry_count;
            if (entry.material_index < materials.size())
            {
                MaterialEntry& material = materials[entry.material_index];
                --material.geometry_count;
                if (material.geometry_count == 0)
                    material.release_requested = true;
            }
            entry = {};
        }
        return true;
    }

    bool destroy_released_materials() noexcept
    {
        for (auto& material : materials)
        {
            if (!material.record || !material.release_requested)
            {
                continue;
            }
            if (material.geometry_count != 0 || material.record.use_count() != 1)
            {
                release_scan_pending = true;
                continue;
            }
            if (!material.backend_retention_released)
            {
                if (!device.release_sampled_opaque_material(material.record->handle()))
                    return false;
                material.backend_retention_released = true;
            }
            if (!material.backend_material_destroyed)
            {
                if (!device.destroy_sampled_opaque_material(material.record->handle()))
                    return false;
                material.backend_material_destroyed = true;
            }
            if (material.texture_index >= world_textures.size() ||
                world_textures[material.texture_index].handle != material.record->texture() ||
                world_textures[material.texture_index].material_count == 0)
            {
                return false;
            }
            --world_textures[material.texture_index].material_count;
            if (material.lightmap_texture_index < world_textures.size())
            {
                if (world_textures[material.lightmap_texture_index].handle !=
                        material.record->lightmap() ||
                    world_textures[material.lightmap_texture_index].material_count == 0)
                    return false;
                --world_textures[material.lightmap_texture_index].material_count;
            }
            for (std::size_t index = 0; index < material.auxiliary_texture_count; ++index)
            {
                const std::size_t texture_index = material.auxiliary_texture_indices[index];
                if (texture_index >= world_textures.size() ||
                    world_textures[texture_index].material_count == 0)
                    return false;
                --world_textures[texture_index].material_count;
            }
            material = {};
        }
        return true;
    }

    bool destroy_released_textures() noexcept
    {
        for (auto entry = world_textures.begin(); entry != world_textures.end();)
        {
            const bool lifetime_ended =
                destroying || (unloading_level && entry->source_generation == level_generation);
            if (entry->material_count != 0 || !lifetime_ended)
            {
                ++entry;
                continue;
            }
            ++texture_destroy_count;
            if (texture_destroy_count <= 16 || (texture_destroy_count & 31u) == 0)
            {
                Msg("* R5 texture destroys: count=%zu name='%s' generation=%llu "
                    "renderer=%u level=%u",
                    texture_destroy_count, entry->canonical_name.c_str(),
                    static_cast<unsigned long long>(entry->source_generation), destroying ? 1u : 0u,
                    unloading_level ? 1u : 0u);
                FlushLog();
            }
            if (!device.destroy_sampled_image(entry->handle))
                return false;
            const std::size_t removed = static_cast<std::size_t>(entry - world_textures.begin());
            entry = world_textures.erase(entry);
            for (auto& material : materials)
            {
                if (material.record && material.texture_index > removed)
                    --material.texture_index;
                if (material.record && material.lightmap_texture_index > removed &&
                    material.lightmap_texture_index < world_queue_capacity)
                    --material.lightmap_texture_index;
                if (material.record)
                {
                    for (std::size_t index = 0; index < material.auxiliary_texture_count; ++index)
                    {
                        if (material.auxiliary_texture_indices[index] > removed)
                            --material.auxiliary_texture_indices[index];
                    }
                }
            }
        }
        return true;
    }

    bool destroy_released_meshes() noexcept
    {
        for (auto& mesh : meshes)
        {
            if (!valid_handle_value(mesh.handle) || !mesh.release_requested)
                continue;
            if (mesh.geometry_count != 0)
            {
                release_scan_pending = true;
                continue;
            }
            const MeshHandle handle = mesh.handle;
            if (!device.destroy_mesh(handle))
                return false;
            mesh = {};
        }
        return true;
    }

    bool collect_released_resources() noexcept
    {
        if (!release_scan_pending && !destroying && !unloading_level)
            return true;
        release_scan_pending = false;
        if (!release_unused_geometries())
            return false;
        for (auto& material : materials)
        {
            if (material.record && material.geometry_count == 0 && material.record.use_count() == 1)
                material.release_requested = true;
        }
        if (device.recording_active())
        {
            release_scan_pending = true;
            return true;
        }
        if (!destroy_released_materials())
            return false;
        if (!destroy_released_textures())
            return false;
        return destroy_released_meshes();
    }

    TextureHandle environment_texture(const std::string& identity,
        std::string& canonical_name, bool cube = true, std::uint32_t layers = 1) noexcept
    {
        if (!canonical_world_name(identity.c_str(), canonical_name, true))
        {
            return {};
        }
        const auto cached = std::find_if(environment_textures.begin(), environment_textures.end(),
            [&canonical_name](const EnvironmentTextureEntry& entry)
            { return entry.canonical_name == canonical_name; });
        if (cached != environment_textures.end())
            return cached->handle;
        try
        {
            environment_textures.push_back({canonical_name, {}});
        }
        catch (...)
        {
            return {};
        }
        EnvironmentTextureEntry& entry = environment_textures.back();
        string_path resolved_path;
        bool level_local = false;
        if (!resolve_world_texture_path(canonical_name, resolved_path, level_local))
        {
            Msg("! R5 environment texture unavailable: '%s'", canonical_name.c_str());
            return {};
        }
        entry.handle = request_dds_sampled_image(resolved_path, cube, layers);
        SampledImageInfo uploaded;
        if (!valid_handle_value(entry.handle) ||
            !device.sampled_image_info(entry.handle, uploaded) ||
            uploaded.cube != cube || uploaded.array_layers != (cube ? 6U : layers))
        {
            Msg("! R5 environment texture upload failed: '%s'", canonical_name.c_str());
            return {};
        }
        Msg("* R5 environment %s: '%s' %ux%u mips=%u",
            cube ? "cubemap" : "texture", canonical_name.c_str(),
            uploaded.width, uploaded.height, uploaded.mip_levels);
        FlushLog();
        return entry.handle;
    }

    R5RenderDeviceRender& device;
    std::mutex dds_mutex;
    std::condition_variable dds_wake;
    std::deque<DdsPreparationJob> dds_jobs;
    // reduce_lod_texture_list, in the form that r4_texture_skipped_mips needs.
    std::shared_ptr<const std::vector<std::string>> reduced_textures =
        std::make_shared<const std::vector<std::string>>();
    std::deque<DdsPreparationResult> dds_results;
    std::array<std::thread, 2> dds_workers;
    std::size_t dds_ready_bytes = 0;
    bool dds_stop = false;
    Fmatrix model;
    Fmatrix view;
    Fmatrix projection;
    Fmatrix queued_view;
    Fmatrix queued_projection;
    Fmatrix queued_hud_projection;
    Fmatrix queued_camera_projection;
    Fmatrix previous_view;
    Fmatrix previous_projection;
    Fvector4 tree_wind = {};
    Fvector4 tree_wave = {};
    Fvector4 previous_tree_wind = {};
    Fvector4 previous_tree_wave = {};
    // Distance at which R4 leaves out detail textures.
    float near_range = 0.f;
    float tree_lod_start = 0.f;
    float tree_lod_end = 0.f;
    std::array<WorldSubmission, world_queue_capacity> world_queue = {};
    std::array<DynamicWorldGeometry, world_queue_capacity> world_queue_dynamic = {};
    std::vector<DynamicWorldGeometry> skeletal_geometry_scratch;
    std::vector<ShadowModelDraw> spot_shadow_casters;
    std::vector<ShadowStaticDraw> spot_shadow_static_casters;
    std::vector<ShadowTreeDraw> spot_shadow_tree_casters;
    std::vector<SpotShadowLightDraw> spot_shadow_lights;
    std::unordered_map<std::uint64_t, std::uint32_t> spot_shadow_cached_sizes;
    std::array<TreeWorldSubmission, world_queue_capacity> world_queue_tree = {};
    std::vector<LodWorldSubmission> world_queue_lods;
    std::unique_ptr<CDetailManager> details;
    std::vector<DetailResource> detail_resources;
    std::vector<DetailSubmission> detail_submissions;
    std::vector<ParticleSubmission> particle_submissions;
    std::array<bool, world_queue_capacity> world_queue_is_dynamic = {};
    // Whether the draw belongs to the level, which does not move.
    std::array<bool, world_queue_capacity> world_queue_is_level = {};
    std::array<bool, world_queue_capacity> world_queue_is_skeletal_dynamic = {};
    std::array<std::size_t, world_queue_capacity> world_queue_skeletal_scratch_index = {};
    std::array<std::shared_ptr<const GeometryRecord>, world_queue_capacity> world_queue_geometry =
        {};
    std::array<std::shared_ptr<const SampledOpaqueMaterialRecord>, world_queue_capacity>
        world_queue_material = {};
    std::array<std::unique_ptr<R5RenderVisual>, world_queue_capacity> visuals = {};
    std::array<std::size_t, world_queue_capacity> free_visual_slots = {};
    std::unordered_map<const R5RenderVisual*, std::size_t> visual_indices;
    std::size_t next_visual_slot = 0;
    std::size_t free_visual_slot_count = 0;
    std::size_t live_visual_count = 0;
    std::uint64_t calculate_profile_count = 0;
    std::uint64_t calculate_slow_count = 0;
    xray::render::r5::R5GameplaySceneSnapshot gameplay_scene_scratch;
    std::vector<xray::render::r5::R5GameplayDrawInput> gameplay_inputs_scratch;
    std::vector<xray::render::r5::R5GameplayDrawInput> level_decal_inputs_scratch;
    std::vector<xray::render::r5::R5GameplayDrawInput> water_inputs_scratch;
    std::vector<OrderedDraw> transparent_draws_scratch;
    std::vector<OrderedDraw> distortion_draws_scratch;
    // The draws refer to these until the scene is built.
    std::vector<R5SpriteMesh> sky_meshes;
    std::map<shared_str, std::shared_ptr<const SampledOpaqueMaterialRecord>> effect_materials;
    // Displays of the devices in the hands, and of objects fixed to the camera.
    std::vector<R5SpriteMesh> hud_displays;
    std::vector<R5SpriteMesh> camera_displays;
    std::vector<xray::render::r5::R5GameplayDrawInput> flare_inputs_scratch;
    std::mutex wallmark_mutex;
    xray::render::r5::R5WallmarkProjector wallmark_projector;
    // About 2 MiB of vertices at most.
    xray::render::r5::R5WallmarkStore<shared_str, xray::render::r5::R5WallmarkVertex>
        static_wallmarks{4096, 98'304};
    // Wallmarks on the characters of this frame, then the static ones.
    std::vector<xray::render::r5::R5WallmarkBatch<shared_str>> wallmark_batches;
    std::vector<std::uint32_t> wallmark_indices;
    std::array<GeometryEntry, world_queue_capacity> geometries = {};
    std::array<MaterialEntry, world_queue_capacity> materials = {};
    std::array<MeshEntry, world_queue_capacity> meshes = {};
    std::vector<WorldTextureEntry> world_textures;
    std::vector<EnvironmentTextureEntry> environment_textures;
    std::array<TextureHandle, 2> frame_environment_textures = {};
    xray::render::r5::R5GameplayEnvironmentImages frame_environment_images;
    xray::render::r5::R5ExposureFeedback exposure_feedback;
    xray::render::r5::R5NoiseShift noise_shift;
    std::vector<std::pair<std::string, std::string>> material_fallbacks;
    std::unordered_map<std::string, R4MaterialRecipeData> r4_material_recipes;
    std::unordered_set<std::string> reported_materials;
    std::vector<LevelVertexBuffer> level_vertex_buffers;
    std::vector<LevelIndexBuffer> level_index_buffers;
    std::vector<LevelSlideWindowItem> level_slide_windows;
    std::vector<LevelTreeMesh> level_tree_meshes;
    std::vector<LevelMeshCacheEntry> level_mesh_cache;
    MeshHandle level_sampled_mesh;
    MeshHandle level_deferred_static_lmh_mesh;
    MeshHandle light_sphere_mesh;
    GeometrySlice light_sphere_slice;
    MeshHandle light_cone_mesh;
    GeometrySlice light_cone_slice;
    MeshHandle rain_splash_mesh;
    std::uint32_t rain_splash_index_count = 0;
    std::vector<std::pair<shared_str, shared_str>> level_materials;
    std::vector<R5RenderVisual*> level_visuals;
    std::vector<R5RenderVisual*> level_roots;
    std::vector<std::unique_ptr<R5LevelSector>> level_sectors;
    std::vector<R5LevelPortal> level_portals;
    std::unique_ptr<CDB::MODEL> level_portal_model;
    CDB::COLLIDER sector_collider;
    bool static_collection_active = false;
    const CFrustum* static_frustum = nullptr;
    u32 static_frustum_mask = 0;
    xray::render::r5::R5StaticVisits static_visits;
    std::vector<std::pair<std::string, R5RenderVisual*>> model_prototypes;
    xray::render::r5::R5ModelPool<R5RenderVisual> model_pool;
    // Deleted while a frame was being rendered; retired between frames.
    std::vector<R5RenderVisual*> models_to_retire;
    std::unordered_set<R5Light*> light_adapters;
    std::unordered_map<const R5Light*, R5IndirectLightCache> indirect_light_cache;
    CDB::COLLIDER indirect_light_collider;
    xr_vector<ref_light> level_static_lights;
    xr_vector<ISpatial*> visible_light_spatials;
    std::vector<xray::render::r5::FrameLight> visible_lights_scratch;
    // A light of the deferred pass, in world space.
    struct LocalLight
    {
        xray::render::r5::FrameLight light;
        float fade = 1.f;
        std::uint32_t first_view = 0;
        std::uint32_t view_count = 0;
        std::uint32_t projected_material = xray::render::r5::R5GameplayInvalidIndex;
    };
    std::vector<LocalLight> local_lights;
    struct LocalLightView
    {
        xray::render::r5::R5SpotProjection projection;
        std::uint64_t identity = 0;
        std::optional<xray::render::r5::SpotShadowTile> tile;
    };
    std::vector<LocalLightView> local_light_views;
    xray::render::r5::R5ShadowMapCache shadow_map_cache;
    std::vector<xray::render::r5::SpotShadowTile> shadow_tiles;
    std::vector<std::array<float, 4>> moving_casters_scratch;
    // Bounds of the rigid objects of this frame and the previous one, by a hash
    // of mesh and transform. An object that lies still is in both.
    std::unordered_map<std::uint64_t, std::array<float, 4>> rigid_casters;
    std::unordered_map<std::uint64_t, std::array<float, 4>> previous_rigid_casters;
    std::size_t shadow_maps = 0;
    std::size_t shadow_maps_drawn = 0;
    // Projected textures by name. A null record marks a texture that failed.
    std::unordered_map<std::string,
        std::shared_ptr<const SampledOpaqueMaterialRecord>> light_textures;
    std::vector<const R5Light*> collected_lights_scratch;
    std::vector<VisibleSector> visible_sectors_scratch;
    std::vector<IRender_Sector*> visible_sector_set_scratch;
    xr_vector<ISpatial*> spatial_results_scratch;
    xr_vector<ISpatial*> caster_spatials_scratch;
    std::vector<CFrustum> caster_frusta_scratch;
    // Objects in the views of the shadow maps, with duplicates.
    xr_vector<ISpatial*> light_view_spatials;
    // Level draws that the running traversal reaches, also those of an earlier one.
    std::size_t level_draw_visits = 0;
    // R4 renders the actor once for the camera and once for shadow maps, and
    // the actor decides what each of them sees.
    bool shadow_phase = false;
    struct DrawRange
    {
        std::size_t first = 0;
        std::size_t end = 0;
        bool contains(std::size_t index) const { return index >= first && index < end; }
    };
    DrawRange camera_only_draws;
    DrawRange shadow_only_draws;
    // The draws from here on are only for the shadow maps.
    std::size_t world_queue_caster_first = world_queue_capacity;
    bool sun_has_casters = false;
    bool object_may_trace = true;
    std::array<std::string, 2> environment_name_scratch;
    std::array<std::string, 2> sky_name_scratch;
    std::array<std::string, 2> cloud_name_scratch;
    std::string rain_name_scratch;
    xray::render::r5::FrameLightSet frame_lights;
    xray::render::r5::FrameEnvironment frame_environment;
    bool light_accumulation_reported = false;
    bool gameplay_draw_limit_reported = false;
    std::size_t model_create_requests = 0;
    std::size_t model_cache_hits = 0;
    std::size_t model_cache_misses = 0;
    std::size_t mesh_upload_count = 0;
    std::uint64_t mesh_upload_bytes = 0;
    std::size_t texture_upload_count = 0;
    std::uint64_t texture_upload_bytes = 0;
    std::size_t texture_destroy_count = 0;
    std::size_t visual_duplicate_count = 0;
    std::uint64_t level_generation = 1;
    std::size_t world_queue_size = 0;
    WorldQueuePhase world_queue_phase = WorldQueuePhase::Idle;
    bool world_collection_failed = false;
    bool snapshot_omission_reported = false;
    bool snapshot_failure_reported = false;
    std::vector<std::string> reported_omissions;

    void report_omission_once(std::string_view reason, LPCSTR shader = "",
        LPCSTR texture = "") noexcept
    {
        constexpr std::size_t report_limit = 64;
        if (reported_omissions.size() >= report_limit)
            return;
        try
        {
            std::string message(reason);
            if (shader && shader[0])
                message.append(" '").append(shader).append("' / '")
                    .append(texture ? texture : "").append("'");
            if (std::find(reported_omissions.begin(), reported_omissions.end(), message) !=
                reported_omissions.end())
            {
                return;
            }
            reported_omissions.push_back(message);
            Msg("! R5 omitted a draw: %s", message.c_str());
            if (reported_omissions.size() == report_limit)
                Msg("! R5 omitted a draw: further omissions are not reported");
        }
        catch (...)
        {
        }
    }
    bool calculate_active = false;
    bool hud_collection_active = false;
    bool dynamic_force_exact_bones = true;
    GeometryOwnerToken owner_token;
    R5RenderVisual* bootstrap_visual = nullptr;
    R5RenderVisual* bootstrap_visual_secondary = nullptr;
    std::array<std::unique_ptr<R5ControlledRenderable>, 2> controlled_renderables = {};
    ISpatial_DB* spatial_space = nullptr;
    bool controlled_scene_ready = false;
    bool sampled_bootstrap_installed = false;
    bool unloading_level = false;
    bool destroying = false;
    bool release_scan_pending = false;
    BOOL hud = FALSE;
    BOOL camera_attached = FALSE;
    BOOL invisible = FALSE;
    // The object whose visuals arrive, as set_Object of R4.
    IRenderable* object = nullptr;
    std::optional<std::uint32_t> object_light;
    // The first element lights everything that belongs to no object. R4 leaves
    // the light of an arbitrary object there; this one is for the viewer.
    std::vector<R5ObjectLight> object_lights = std::vector<R5ObjectLight>(1);
    std::array<std::uint32_t, world_queue_capacity> world_queue_object_light = {};
    std::uint32_t object_trace_turn = 0;
    std::uint32_t object_traces = 0;
    double object_light_ms = 0.0;
    // The submissions before this one are level geometry.
    std::size_t world_queue_static_count = 0;
    std::vector<std::unique_ptr<R5HemiLight>> level_hemi_lights;
    bool created = false;
};

R5RenderInterface::R5RenderInterface(R5RenderDeviceRender& device)
    : m_impl(std::make_unique<Impl>(device))
{
    m_impl->owner_token.identity = allocate_geometry_owner_identity();
    m_impl->owner_token.generation = 1;
    hud_loading = false;
    m_skinning = -1;
    m_MSAASample = -1;
    ViewBase._clear();
    View = &ViewBase;
    g_pMotionsContainer = xr_new<motions_container>();
}

R5RenderInterface::~R5RenderInterface()
{
    destroy();
    g_pMotionsContainer->clean(false);
    xr_delete(g_pMotionsContainer);
}

IRender_interface::GenerationLevel R5RenderInterface::get_generation()
{
    return GENERATION_R2;
}

bool R5RenderInterface::is_sun_static()
{
    return false;
}

DWORD R5RenderInterface::get_dx_level()
{
    return 0x000A0001;
}

void R5RenderInterface::create()
{
    if (m_impl->created)
        return;
    m_impl->destroying = false;
    const bool particles_loaded = m_impl->particle_library.load();
    R_ASSERT2(particles_loaded, "R5 particle library creation failed");

    const StaticMeshData mesh = xray::render::r5::make_static_mesh_data(
        cube_vertices.data(), cube_vertices.size(), cube_indices.data(), cube_indices.size());
    const MeshHandle cube_mesh = create_static_mesh(mesh);
    R_ASSERT2(valid_handle_value(cube_mesh), "R5 bootstrap static cube creation failed");
    if (!valid_handle_value(cube_mesh))
        return;
    Impl::MeshEntry* mesh_entry = nullptr;
    const std::size_t mesh_index = m_impl->mesh_entry_index(cube_mesh);
    if (mesh_index < m_impl->meshes.size())
        mesh_entry = &m_impl->meshes[mesh_index];
    R_ASSERT2(mesh_entry, "R5 bootstrap mesh ownership publication failed");
    if (!mesh_entry)
        return;
    PendingMeshOwner pending_mesh(m_impl->device, cube_mesh, mesh_entry->handle);

    const WorldPipelineHandle pipeline = m_impl->device.bootstrap_world_pipeline();
    auto primary_geometry =
        create_geometry_record(cube_mesh, pipeline, cube_primary_slice, cube_bounds);
    R_ASSERT2(primary_geometry, "R5 primary bootstrap geometry publication failed");
    if (!primary_geometry)
    {
        return;
    }

    m_impl->bootstrap_visual = create_visual(primary_geometry);
    R_ASSERT2(m_impl->bootstrap_visual, "R5 bootstrap visual creation failed");
    if (!m_impl->bootstrap_visual)
    {
        const bool rolled_back = m_impl->rollback_unpublished_geometry(primary_geometry.get());
        R_ASSERT2(rolled_back, "R5 primary bootstrap geometry rollback failed");
        primary_geometry.reset();
        return;
    }

    pending_mesh.release();

    auto secondary_geometry =
        create_geometry_record(cube_mesh, pipeline, cube_secondary_slice, cube_bounds);
    R_ASSERT2(secondary_geometry, "R5 secondary bootstrap geometry publication failed");
    if (!secondary_geometry)
    {
        R5RenderVisual* visual = m_impl->bootstrap_visual;
        const bool destroyed = destroy_visual(visual);
        R_ASSERT2(destroyed, "R5 primary bootstrap visual rollback failed");
        return;
    }

    m_impl->bootstrap_visual_secondary = create_visual(secondary_geometry);
    R_ASSERT2(m_impl->bootstrap_visual_secondary, "R5 secondary bootstrap visual creation failed");
    if (!m_impl->bootstrap_visual_secondary)
    {
        const bool rolled_back = m_impl->rollback_unpublished_geometry(secondary_geometry.get());
        R_ASSERT2(rolled_back, "R5 secondary bootstrap geometry rollback failed");
        secondary_geometry.reset();
        R5RenderVisual* visual = m_impl->bootstrap_visual;
        const bool destroyed = destroy_visual(visual);
        R_ASSERT2(destroyed, "R5 primary bootstrap visual rollback failed");
        return;
    }

    // The engine owns and publishes the canonical render and physics spatial
    // databases after device creation. R5 must not install a private bootstrap
    // database or synthetic renderables ahead of the real application lifecycle.
    m_impl->created = true;
}

void R5RenderInterface::destroy()
{
    if (!m_impl)
        return;

    m_impl->stop_dds_workers();

    for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
    {
        m_impl->world_queue[index] = {};
        m_impl->world_queue_dynamic[index] = {};
        m_impl->world_queue_tree[index] = {};
        m_impl->world_queue_is_dynamic[index] = false;
        m_impl->world_queue_is_level[index] = false;
        m_impl->world_queue_geometry[index].reset();
        m_impl->world_queue_material[index].reset();
    }
    m_impl->world_queue_size = 0;
    m_impl->world_queue_lods.clear();
    m_impl->particle_submissions.clear();
    m_impl->wallmark_batches.clear();
    m_impl->world_queue_phase = WorldQueuePhase::Idle;
    m_impl->world_collection_failed = false;
    m_impl->calculate_active = false;
    m_impl->hud_collection_active = false;
    m_impl->dynamic_force_exact_bones = true;
    m_impl->hud = FALSE;
    m_impl->camera_attached = FALSE;
    m_impl->invisible = FALSE;
    level_Unload();
    // Their names must not outlive the string container of xrCore.
    r5_sky_effects() = {};
    r5_take_tracers();
    r5_take_requested_effect_textures();
    for (auto& entry : m_impl->environment_textures)
    {
        if (!valid_handle_value(entry.handle))
            continue;
        const bool destroyed = m_impl->device.destroy_sampled_image(entry.handle);
        R_ASSERT2(destroyed, "R5 environment cubemap destruction failed");
    }
    m_impl->environment_textures.clear();
    m_impl->frame_environment_textures = {};
    m_impl->frame_environment_images = {};
    for (R5Light* light : m_impl->light_adapters)
    {
        if (light)
            light->set_active(false);
    }
    m_impl->indirect_light_cache.clear();
    m_impl->frame_lights.clear();
    m_impl->local_lights.clear();
    m_impl->local_light_views.clear();
    m_impl->shadow_map_cache.clear();
    m_impl->light_textures.clear();
    m_impl->light_accumulation_reported = false;
    m_impl->controlled_scene_ready = false;
    m_impl->sampled_bootstrap_installed = false;
    for (auto& producer : m_impl->controlled_renderables)
        producer.reset();
    m_impl->spatial_space = nullptr;
    m_impl->bootstrap_visual = nullptr;
    m_impl->bootstrap_visual_secondary = nullptr;
    m_impl->model_prototypes.clear();
    m_impl->model_pool.clear();
    m_impl->models_to_retire.clear();
    for (auto& owned : m_impl->visuals)
    {
        if (!owned)
            continue;
        R5RenderVisual* visual = owned.get();
        const bool destroyed = destroy_visual(visual);
        R_ASSERT2(destroyed, "R5 visual destruction failed");
    }
    m_impl->particle_library.clear();
    for (auto& entry : m_impl->geometries)
    {
        if (entry.record)
            entry.pending_release = true;
    }
    for (auto& material : m_impl->materials)
    {
        if (material.record)
            material.release_requested = true;
    }
    for (auto& mesh : m_impl->meshes)
    {
        if (valid_handle_value(mesh.handle))
            mesh.release_requested = true;
    }
    ++m_impl->owner_token.generation;
    if (m_impl->owner_token.generation == 0)
        m_impl->owner_token.generation = 1;
    m_impl->created = false;
    m_impl->destroying = true;

    const bool resources_destroyed = m_impl->collect_released_resources();
    R_ASSERT2(resources_destroyed, "R5 geometry or mesh destruction failed");
}

void R5RenderInterface::reset_begin()
{
}
void R5RenderInterface::reset_end()
{
}

bool R5RenderInterface::load_detail_resources() noexcept
{
    unload_detail_resources();
    try
    {
        m_impl->details = std::make_unique<CDetailManager>();
        m_impl->details->Load();
        if (!m_impl->details->dtFS)
        {
            Msg("* R5 details: level.details unavailable");
            return true;
        }

        m_impl->detail_resources.reserve(m_impl->details->objects.size());
        for (CDetail* object : m_impl->details->objects)
        {
            if (!object || object->number_vertices == 0 || object->number_indices == 0)
                return false;

            std::vector<VertexTree> vertices(object->number_vertices);
            const float height = object->bv_bb.max.y - object->bv_bb.min.y;
            const auto quantize = [](float value)
            {
                return static_cast<std::int16_t>(std::clamp<long>(
                    std::lround(value * 2048.f), -32768L, 32767L));
            };
            const auto pack_normal = [](Fvector normal)
            {
                if (normal.square_magnitude() <= EPS_S)
                    normal.set(0.f, 1.f, 0.f);
                else
                    normal.normalize();
                const auto channel = [](float value)
                {
                    return static_cast<std::uint32_t>(
                        std::clamp(value * .5f + .5f, 0.f, 1.f) * 255.f + .5f);
                };
                return channel(normal.z) | (channel(normal.y) << 8u) |
                       (channel(normal.x) << 16u) | 0xff000000u;
            };
            for (u32 index = 0; index < object->number_vertices; ++index)
            {
                const IRender_DetailModel::fvfVertexIn& source = object->vertices[index];
                VertexTree& destination = vertices[index];
                std::copy_n(&source.P.x, 3, destination.position);
                Fvector normal = source.P;
                normal.y += .75f;
                destination.normal_hemi = pack_normal(normal);
                destination.texcoord[0] = quantize(source.u);
                destination.texcoord[1] = quantize(source.v);
                destination.texcoord[2] = quantize(height > EPS_S ?
                    (source.P.y - object->bv_bb.min.y) / height : 0.f);
                destination.texcoord[3] = 0;
            }

            // The graph's merged opaque pipeline remains back-face culled.
            // R4 detail cards use CULL_NONE, so retain the same visible faces
            // by appending the reversed winding once at upload time.
            std::vector<std::uint16_t> indices;
            indices.reserve(static_cast<std::size_t>(object->number_indices) * 2u);
            indices.insert(indices.end(), object->indices,
                object->indices + object->number_indices);
            for (u32 index = 0; index < object->number_indices; index += 3)
            {
                indices.push_back(object->indices[index]);
                indices.push_back(object->indices[index + 2]);
                indices.push_back(object->indices[index + 1]);
            }

            const StaticMeshData mesh_data = xray::render::r5::make_typed_static_mesh_data(
                vertices.data(), vertices.size(), indices.data(), indices.size(),
                xray::render::r5::vertex_tree_layout());
            MeshHandle mesh = create_static_mesh(mesh_data);
            if (!valid_handle_value(mesh))
                return false;
            auto material = acquire_world_material(
                object->shader_name.c_str(), object->texture_name.c_str());
            if (!material)
            {
                const bool destroyed = destroy_static_mesh(mesh);
                R_ASSERT2(destroyed, "R5 detail mesh rollback failed");
                return false;
            }

            Impl::DetailResource resource;
            resource.mesh = mesh;
            resource.material = std::move(material);
            resource.index_count = static_cast<std::uint32_t>(indices.size());
            resource.sphere_center = object->bv_sphere.P;
            resource.sphere_radius = object->bv_sphere.R;
            m_impl->detail_resources.push_back(std::move(resource));
        }
        Msg("* R5 details: models=%zu graph_meshes=%zu",
            m_impl->details->objects.size(), m_impl->detail_resources.size());
        FlushLog();
        return true;
    }
    catch (...)
    {
        unload_detail_resources();
        return false;
    }
}

void R5RenderInterface::unload_detail_resources() noexcept
{
    m_impl->detail_submissions.clear();
    for (Impl::DetailResource& resource : m_impl->detail_resources)
    {
        resource.material.reset();
        if (valid_handle_value(resource.mesh))
        {
            MeshHandle mesh = resource.mesh;
            const bool destroyed = destroy_static_mesh(mesh);
            R_ASSERT2(destroyed, "R5 detail mesh destruction failed");
        }
    }
    m_impl->detail_resources.clear();
    if (m_impl->details)
    {
        if (m_impl->details->dtFS)
            m_impl->details->Unload();
        m_impl->details.reset();
    }
}

bool R5RenderInterface::load_rain_splash_resource() noexcept
{
    unload_rain_splash_resource();
    IReader* reader = FS.r_open("$game_meshes$", "dm\\rain.dm");
    if (!reader)
    {
        Msg("! R5 rain splashes: dm\\rain.dm is unavailable");
        return false;
    }

    CDetail model;
    model.vertices = nullptr;
    model.indices = nullptr;
    model.number_vertices = 0;
    model.number_indices = 0;
    try
    {
        model.Load(reader);
        FS.r_close(reader);
        reader = nullptr;
        if (model.number_vertices == 0 || model.number_indices == 0)
        {
            model.Unload();
            return false;
        }

        std::vector<VertexPositionTexcoord> vertices(model.number_vertices);
        for (u32 index = 0; index != model.number_vertices; ++index)
        {
            const IRender_DetailModel::fvfVertexIn& source = model.vertices[index];
            vertices[index] = {{source.P.x, source.P.y, source.P.z},
                {source.u, source.v}};
        }
        std::vector<std::uint32_t> indices(
            model.indices, model.indices + model.number_indices);
        model.Unload();

        m_impl->rain_splash_mesh = create_static_mesh(
            xray::render::r5::make_static_mesh_data(vertices.data(), vertices.size(),
                indices.data(), indices.size()));
        if (!valid_handle_value(m_impl->rain_splash_mesh))
            return false;
        m_impl->rain_splash_index_count =
            static_cast<std::uint32_t>(indices.size());
        Msg("* R5 rain splashes: dm\\rain.dm vertices=%zu indices=%zu mesh_slot=%u",
            vertices.size(), indices.size(), m_impl->rain_splash_mesh.slot);
        FlushLog();
        return true;
    }
    catch (...)
    {
        if (reader)
            FS.r_close(reader);
        model.Unload();
        unload_rain_splash_resource();
        return false;
    }
}

void R5RenderInterface::unload_rain_splash_resource() noexcept
{
    m_impl->rain_splash_index_count = 0;
    if (!valid_handle_value(m_impl->rain_splash_mesh))
        return;
    MeshHandle mesh = m_impl->rain_splash_mesh;
    const bool destroyed = destroy_static_mesh(mesh);
    R_ASSERT2(destroyed, "R5 rain splash mesh destruction failed");
    m_impl->rain_splash_mesh = {};
}

bool R5RenderInterface::collect_detail_submissions(std::size_t maximum_count) noexcept
{
    m_impl->detail_submissions.clear();
    CDetailManager* details = m_impl->details.get();
    if (!details || m_impl->detail_resources.size() != details->objects.size() ||
        maximum_count == 0 || !details->r5_UpdateVisible())
    {
        return true;
    }

    const CEnvironment* environment =
        g_pGamePersistent ? &g_pGamePersistent->Environment() : nullptr;
    details->swing_current.lerp(details->swing_desc[0], details->swing_desc[1],
        environment ? environment->wind_strength_factor : .3f);
    float delta = Device.fTimeGlobal - details->m_global_time_old;
    if (delta < 0.f || delta > 1.f)
        delta = .03f;
    details->m_global_time_old = Device.fTimeGlobal;
    details->m_time_rot_1 += PI_MUL_2 * delta /
        std::max(details->swing_current.rot1, EPS_S);
    details->m_time_rot_2 += PI_MUL_2 * delta /
        std::max(details->swing_current.rot2, EPS_S);
    details->m_time_pos += delta * details->swing_current.speed;

    std::array<Fvector4, 3> winds = {};
    winds[1].set(_sin(details->m_time_rot_1), 0.f,
        _cos(details->m_time_rot_1), 0.f).normalize().mul(details->swing_current.amp1);
    winds[2].set(_sin(details->m_time_rot_2), 0.f,
        _cos(details->m_time_rot_2), 0.f).normalize().mul(details->swing_current.amp2);
    std::array<Fvector4, 3> waves = {};
    waves[1].set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, details->m_time_pos);
    waves[2].set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, details->m_time_pos);
    waves[1].div(PI_MUL_2);
    waves[2].div(PI_MUL_2);

    try
    {
        m_impl->detail_submissions.reserve(maximum_count);
        for (u32 variant = 0; variant < 3 &&
             m_impl->detail_submissions.size() < maximum_count; ++variant)
        {
            CDetailManager::vis_list& visible = details->m_visibles[variant];
            for (u32 object_index = 0; object_index < visible.size() &&
                 m_impl->detail_submissions.size() < maximum_count; ++object_index)
            {
                const Impl::DetailResource& resource =
                    m_impl->detail_resources[object_index];
                for (CDetailManager::SlotItemVec* bucket : visible[object_index])
                {
                    if (!bucket)
                        continue;
                    for (CDetailManager::SlotItem* item : *bucket)
                    {
                        if (!item || item->scale_calculated <= EPS_S)
                            continue;
                        Fmatrix scale;
                        Fmatrix world;
                        scale.scale(item->scale_calculated, item->scale_calculated,
                            item->scale_calculated);
                        world.mul_43(item->mRotY, scale);

                        Impl::DetailSubmission submission;
                        submission.resource_index = object_index;
                        submission.world = snapshot_matrix(world);
                        Fvector center = resource.sphere_center;
                        world.transform_tiny(center);
                        submission.bounding_sphere = {center.x, center.y, center.z,
                            resource.sphere_radius * item->scale_calculated};
                        submission.wind_and_hemi = {winds[variant].x, winds[variant].y,
                            winds[variant].z, item->c_hemi};
                        submission.wave_and_phase = {waves[variant].x, waves[variant].y,
                            waves[variant].z, waves[variant].w};
                        m_impl->detail_submissions.push_back(std::move(submission));
                        if (m_impl->detail_submissions.size() == maximum_count)
                            break;
                    }
                    if (m_impl->detail_submissions.size() == maximum_count)
                        break;
                }
            }
        }
    }
    catch (...)
    {
        m_impl->detail_submissions.clear();
        return false;
    }
    return true;
}

void R5RenderInterface::level_Load(IReader* level)
{
    if (!level || !m_impl->level_visuals.empty())
        return;
    Msg("* R5 level load: begin");
    FlushLog();
    ++m_impl->level_generation;
    if (m_impl->level_generation == 0)
        ++m_impl->level_generation;
    if (m_impl->r4_material_recipes.empty())
    {
        if (!load_r4_material_recipes(m_impl->r4_material_recipes))
        {
            Msg("! R5 level load: R4 shaders.xr blender recipes unavailable");
            FlushLog();
            return;
        }
        Msg("* R5 level load: R4 blender recipes=%zu", m_impl->r4_material_recipes.size());
        FlushLog();
    }

    IReader* shaders = level->open_chunk(fsL_SHADERS);
    if (!shaders || shaders->elapsed() < static_cast<int>(sizeof(u32)))
    {
        Msg("! R5 level load: missing or truncated shader table");
        FlushLog();
        if (shaders)
            shaders->close();
        return;
    }
    const u32 shader_count = shaders->r_u32();
    try
    {
        m_impl->level_materials.resize(shader_count);
        for (u32 index = 0; index < shader_count; ++index)
        {
            xr_string identity;
            shaders->r_stringZ(identity);
            const std::size_t separator = identity.find('/');
            if (identity.empty() || separator == xr_string::npos)
                continue;
            m_impl->level_materials[index].first = identity.substr(0, separator).c_str();
            m_impl->level_materials[index].second = identity.substr(separator + 1).c_str();
        }
    }
    catch (...)
    {
        shaders->close();
        level_Unload();
        return;
    }
    shaders->close();
    Msg("* R5 level load: shader_count=%u", shader_count);
    FlushLog();

    CStreamReader* geometry = FS.rs_open("$level$", "level.geom");
    if (!geometry)
    {
        Msg("! R5 level load: level.geom unavailable");
        FlushLog();
        level_Unload();
        return;
    }
    CStreamReader* vertex_chunk = geometry->open_chunk(fsL_VB);
    CStreamReader* index_chunk = geometry->open_chunk(fsL_IB);
    CStreamReader* slide_window_chunk = geometry->open_chunk(fsL_SWIS);
    bool geometry_valid = vertex_chunk && index_chunk;
    try
    {
        if (geometry_valid)
        {
            geometry_valid =
                vertex_chunk->elapsed() >= sizeof(u32) && index_chunk->elapsed() >= sizeof(u32);
            if (!geometry_valid)
                throw std::runtime_error("truncated R5 level geometry header");
            const u32 vertex_buffer_count = vertex_chunk->r_u32();
            m_impl->level_vertex_buffers.resize(vertex_buffer_count);
            for (u32 buffer = 0; buffer < vertex_buffer_count && geometry_valid; ++buffer)
            {
                std::vector<D3DVERTEXELEMENT9> declaration;
                declaration.reserve(MAXD3DDECLLENGTH + 1);
                for (u32 element_index = 0; element_index <= MAXD3DDECLLENGTH; ++element_index)
                {
                    if (vertex_chunk->elapsed() < sizeof(D3DVERTEXELEMENT9))
                    {
                        geometry_valid = false;
                        break;
                    }
                    D3DVERTEXELEMENT9 element = {};
                    vertex_chunk->r(&element, sizeof(element));
                    declaration.push_back(element);
                    if (element.Stream == 0xff)
                        break;
                }
                Impl::LevelVertexBuffer& destination = m_impl->level_vertex_buffers[buffer];
                destination.declaration = declaration;
                const bool declaration_terminated =
                    !declaration.empty() && declaration.back().Stream == 0xff;
                const bool declaration_supported =
                    declaration_terminated &&
                    declaration_position_texcoord(
                        declaration, destination.stride, destination.position_offset,
                        destination.texcoord_offset, destination.texcoord_type);
                destination.deferred_static_lmh =
                    declaration_supported &&
                    declaration_deferred_static_lmh(declaration, destination.stride);
                destination.deferred_static_compatible =
                    declaration_supported &&
                    (destination.deferred_static_lmh ||
                        declaration_deferred_static_base(
                            declaration, destination.stride, destination.position_offset,
                            destination.texcoord_offset, destination.texcoord_type));
                destination.vertex_color = destination.deferred_static_compatible &&
                    declaration_vertex_color(declaration);
                geometry_valid = geometry_valid && declaration_supported &&
                                 vertex_chunk->elapsed() >= sizeof(u32);
                if (!geometry_valid)
                {
                    Msg("! R5 level load: invalid vertex declaration buffer=%u "
                        "elements=%zu terminated=%u remaining=%d",
                        buffer, declaration.size(), declaration_terminated ? 1u : 0u,
                        vertex_chunk->elapsed());
                    for (std::size_t element_index = 0; element_index < declaration.size();
                        ++element_index)
                    {
                        const D3DVERTEXELEMENT9& element = declaration[element_index];
                        Msg("! R5 level load: decl[%zu] stream=%u offset=%u type=%u "
                            "method=%u usage=%u usage_index=%u",
                            element_index, element.Stream, element.Offset, element.Type,
                            element.Method, element.Usage, element.UsageIndex);
                    }
                    FlushLog();
                    break;
                }
                destination.vertex_count = vertex_chunk->r_u32();
                const std::uint64_t byte_count =
                    static_cast<std::uint64_t>(destination.vertex_count) * destination.stride;
                geometry_valid = destination.vertex_count != 0 &&
                                 byte_count <= static_cast<std::uint64_t>(vertex_chunk->elapsed());
                if (!geometry_valid)
                {
                    Msg("! R5 level load: invalid vertex payload buffer=%u count=%u "
                        "stride=%u bytes=%llu remaining=%d",
                        buffer, destination.vertex_count, destination.stride,
                        static_cast<unsigned long long>(byte_count), vertex_chunk->elapsed());
                    FlushLog();
                    break;
                }
                destination.bytes.resize(static_cast<std::size_t>(byte_count));
                vertex_chunk->r(destination.bytes.data(),
                    static_cast<int>(destination.bytes.size()));
            }

            const u32 index_buffer_count = index_chunk->r_u32();
            m_impl->level_index_buffers.resize(index_buffer_count);
            for (u32 buffer = 0; buffer < index_buffer_count && geometry_valid; ++buffer)
            {
                if (index_chunk->elapsed() < sizeof(u32))
                {
                    geometry_valid = false;
                    break;
                }
                const u32 count = index_chunk->r_u32();
                const std::uint64_t byte_count =
                    static_cast<std::uint64_t>(count) * sizeof(std::uint16_t);
                geometry_valid =
                    count != 0 && byte_count <= static_cast<std::uint64_t>(index_chunk->elapsed());
                if (!geometry_valid)
                {
                    Msg("! R5 level load: invalid index payload buffer=%u count=%u "
                        "bytes=%llu remaining=%d",
                        buffer, count, static_cast<unsigned long long>(byte_count),
                        index_chunk->elapsed());
                    FlushLog();
                    break;
                }
                auto& destination = m_impl->level_index_buffers[buffer].indices;
                destination.resize(count);
                index_chunk->r(destination.data(), static_cast<int>(byte_count));
            }

            if (geometry_valid && slide_window_chunk)
            {
                if (slide_window_chunk->elapsed() < sizeof(u32))
                    throw std::runtime_error("truncated R5 slide-window header");
                const u32 item_count = slide_window_chunk->r_u32();
                m_impl->level_slide_windows.resize(item_count);
                for (u32 item = 0; item < item_count; ++item)
                {
                    constexpr u32 header_words = 5;
                    if (slide_window_chunk->elapsed() < header_words * sizeof(u32))
                        throw std::runtime_error("truncated R5 slide-window item");
                    slide_window_chunk->advance(4 * sizeof(u32));
                    const u32 window_count = slide_window_chunk->r_u32();
                    const std::uint64_t window_bytes =
                        static_cast<std::uint64_t>(window_count) * sizeof(FSlideWindow);
                    if (window_count == 0 ||
                        window_bytes > static_cast<std::uint64_t>(slide_window_chunk->elapsed()))
                    {
                        throw std::runtime_error("invalid R5 slide-window payload");
                    }
                    auto& windows = m_impl->level_slide_windows[item].windows;
                    windows.resize(window_count);
                    slide_window_chunk->r(windows.data(), static_cast<int>(window_bytes));
                }
            }
        }
    }
    catch (...)
    {
        geometry_valid = false;
    }
    if (vertex_chunk)
        vertex_chunk->close();
    if (index_chunk)
        index_chunk->close();
    if (slide_window_chunk)
        slide_window_chunk->close();
    FS.r_close(geometry);
    if (!geometry_valid)
    {
        Msg("! R5 level load: level.geom parse failed");
        FlushLog();
        level_Unload();
        return;
    }
    Msg("* R5 level load: geometry buffers vertex=%zu index=%zu",
        m_impl->level_vertex_buffers.size(), m_impl->level_index_buffers.size());
    FlushLog();

    std::vector<VertexPositionTexcoord> shared_vertices;
    std::vector<VertexDeferredStaticLmh> shared_deferred_vertices;
    std::vector<std::uint16_t> shared_indices;
    try
    {
        std::size_t vertex_total = 0;
        std::size_t deferred_vertex_total = 0;
        std::size_t index_total = 0;
        for (const Impl::LevelVertexBuffer& source : m_impl->level_vertex_buffers)
        {
            if (source.vertex_count > std::numeric_limits<u32>::max() - vertex_total)
                throw std::overflow_error("R5 shared level vertex count overflow");
            vertex_total += source.vertex_count;
            if (source.deferred_static_compatible)
                deferred_vertex_total += source.vertex_count;
        }
        for (const Impl::LevelIndexBuffer& source : m_impl->level_index_buffers)
        {
            if (source.indices.size() > std::numeric_limits<u32>::max() - index_total)
                throw std::overflow_error("R5 shared level index count overflow");
            index_total += source.indices.size();
        }
        shared_vertices.resize(vertex_total);
        shared_deferred_vertices.resize(deferred_vertex_total);
        shared_indices.resize(index_total);

        std::size_t vertex_cursor = 0;
        std::size_t deferred_vertex_cursor = 0;
        for (Impl::LevelVertexBuffer& source : m_impl->level_vertex_buffers)
        {
            source.shared_first_vertex = static_cast<u32>(vertex_cursor);
            for (u32 index = 0; index < source.vertex_count; ++index)
            {
                const std::byte* vertex =
                    source.bytes.data() + static_cast<std::size_t>(index) * source.stride;
                VertexPositionTexcoord& destination = shared_vertices[vertex_cursor + index];
                std::memcpy(destination.position, vertex + source.position_offset,
                    3 * sizeof(float));
                if (source.texcoord_type == D3DDECLTYPE_FLOAT2)
                {
                    std::memcpy(destination.texcoord, vertex + source.texcoord_offset,
                        2 * sizeof(float));
                }
                else
                {
                    std::int16_t packed[2] = {};
                    std::memcpy(packed, vertex + source.texcoord_offset, sizeof(packed));
                    destination.texcoord[0] =
                        std::max(-1.f, static_cast<float>(packed[0]) / 32767.f);
                    destination.texcoord[1] =
                        std::max(-1.f, static_cast<float>(packed[1]) / 32767.f);
                }
            }
            if (source.deferred_static_compatible)
            {
                source.deferred_first_vertex = static_cast<u32>(deferred_vertex_cursor);
                for (u32 index = 0; index < source.vertex_count; ++index)
                {
                    const std::byte* vertex =
                        source.bytes.data() + static_cast<std::size_t>(index) * source.stride;
                    VertexDeferredStaticLmh& destination =
                        shared_deferred_vertices[deferred_vertex_cursor + index];
                    std::memcpy(&destination, vertex, 24);
                    std::memcpy(destination.texcoord, vertex + source.texcoord_offset,
                        sizeof(destination.texcoord));
                    if (source.deferred_static_lmh)
                    {
                        std::memcpy(destination.lightmap_hemi, vertex + 28,
                            sizeof(destination.lightmap_hemi));
                    }
                    else if (source.vertex_color)
                        pack_level_vertex_color(vertex + 24, destination);
                }
                deferred_vertex_cursor += source.vertex_count;
            }
            vertex_cursor += source.vertex_count;
        }

        std::size_t index_cursor = 0;
        for (Impl::LevelIndexBuffer& source : m_impl->level_index_buffers)
        {
            source.shared_first_index = static_cast<u32>(index_cursor);
            std::copy(source.indices.begin(), source.indices.end(),
                shared_indices.begin() + index_cursor);
            index_cursor += source.indices.size();
        }
    }
    catch (...)
    {
        Msg("! R5 level load: shared level geometry conversion failed");
        FlushLog();
        level_Unload();
        return;
    }
    m_impl->level_sampled_mesh = create_static_mesh(
        xray::render::r5::make_static_mesh_data(shared_vertices.data(), shared_vertices.size(),
            shared_indices.data(), shared_indices.size()));
    if (!valid_handle_value(m_impl->level_sampled_mesh))
    {
        Msg("! R5 level load: shared level geometry upload failed");
        FlushLog();
        level_Unload();
        return;
    }
    Msg("* R5 level load: shared geometry vertices=%zu indices=%zu mesh_slot=%u",
        shared_vertices.size(), shared_indices.size(), m_impl->level_sampled_mesh.slot);
    if (!shared_deferred_vertices.empty())
    {
        m_impl->level_deferred_static_lmh_mesh =
            create_static_mesh(xray::render::r5::make_static_mesh_data(
                shared_deferred_vertices.data(), shared_deferred_vertices.size(),
                shared_indices.data(), shared_indices.size()));
        if (!valid_handle_value(m_impl->level_deferred_static_lmh_mesh))
        {
            Msg("! R5 level load: deferred-static shared geometry upload failed");
            FlushLog();
            level_Unload();
            return;
        }
        Msg("* R5 level load: deferred-static-lmh vertices=%zu mesh_slot=%u",
            shared_deferred_vertices.size(), m_impl->level_deferred_static_lmh_mesh.slot);
    }
    std::array<VertexPositionColor, DU_SPHERE_NUMVERTEX> light_sphere_vertices = {};
    for (std::size_t index = 0; index < light_sphere_vertices.size(); ++index)
    {
        light_sphere_vertices[index].position[0] = du_sphere_vertices[index].x;
        light_sphere_vertices[index].position[1] = du_sphere_vertices[index].y;
        light_sphere_vertices[index].position[2] = du_sphere_vertices[index].z;
    }
    m_impl->light_sphere_mesh = create_static_mesh(xray::render::r5::make_static_mesh_data(
        light_sphere_vertices.data(), light_sphere_vertices.size(), du_sphere_faces,
        DU_SPHERE_NUMFACES * 3));
    if (!valid_handle_value(m_impl->light_sphere_mesh))
    {
        Msg("! R5 level load: R4 light sphere upload failed");
        FlushLog();
        level_Unload();
        return;
    }
    m_impl->light_sphere_slice = {0, DU_SPHERE_NUMVERTEX, 0, DU_SPHERE_NUMFACES * 3};
    Msg("* R5 level load: R4 light sphere vertices=%u faces=%u mesh_slot=%u",
        static_cast<u32>(DU_SPHERE_NUMVERTEX), static_cast<u32>(DU_SPHERE_NUMFACES),
        m_impl->light_sphere_mesh.slot);
    std::array<VertexPositionColor, DU_CONE_NUMVERTEX> light_cone_vertices = {};
    for (std::size_t index = 0; index < light_cone_vertices.size(); ++index)
    {
        light_cone_vertices[index].position[0] = du_cone_vertices[index].x;
        light_cone_vertices[index].position[1] = du_cone_vertices[index].y;
        light_cone_vertices[index].position[2] = du_cone_vertices[index].z;
    }
    m_impl->light_cone_mesh = create_static_mesh(xray::render::r5::make_static_mesh_data(
        light_cone_vertices.data(), light_cone_vertices.size(), du_cone_faces,
        DU_CONE_NUMFACES * 3));
    if (!valid_handle_value(m_impl->light_cone_mesh))
    {
        Msg("! R5 level load: R4 light cone upload failed");
        FlushLog();
        level_Unload();
        return;
    }
    m_impl->light_cone_slice = {0, DU_CONE_NUMVERTEX, 0, DU_CONE_NUMFACES * 3};
    Msg("* R5 level load: R4 light cone vertices=%u faces=%u mesh_slot=%u",
        static_cast<u32>(DU_CONE_NUMVERTEX), static_cast<u32>(DU_CONE_NUMFACES),
        m_impl->light_cone_mesh.slot);
    FlushLog();

    IReader* visuals = level->open_chunk(fsL_VISUALS);
    if (!visuals)
    {
        Msg("! R5 level load: visual table unavailable");
        FlushLog();
        level_Unload();
        return;
    }
    bool visual_valid = true;
    for (u32 index = 0;; ++index)
    {
        IReader* visual_reader = visuals->open_chunk(index);
        if (!visual_reader)
            break;
        string64 name;
        xr_sprintf(name, "$level$:%u", index);
        R5RenderVisual* visual = load_visual(name, *visual_reader, true);
        visual_reader->close();
        if (!visual)
        {
            visual_valid = false;
            break;
        }
        try
        {
            m_impl->level_visuals.push_back(visual);
        }
        catch (...)
        {
            R5RenderVisual* rollback = visual;
            destroy_visual(rollback);
            visual_valid = false;
            break;
        }
    }
    visuals->close();
    if (!visual_valid || m_impl->level_visuals.empty())
    {
        Msg("! R5 level load: visual parse failed count=%zu", m_impl->level_visuals.size());
        FlushLog();
        level_Unload();
        return;
    }

    std::vector<bool> referenced(m_impl->level_visuals.size(), false);
    std::vector<std::vector<u32>> linked_children(m_impl->level_visuals.size());
    for (std::size_t visual_index = 0; visual_index < m_impl->level_visuals.size(); ++visual_index)
    {
        R5RenderVisual* visual = m_impl->level_visuals[visual_index];
        if (!visual || visual->linked_child_ids_.empty())
            continue;
        if (visual->getType() != MT_HIERRARHY && visual->getType() != MT_LOD &&
            !is_skeletal_visual_type(visual->getType()))
        {
            visual_valid = false;
            break;
        }
        linked_children[visual_index] = visual->linked_child_ids_;
        for (u32 child_id : visual->linked_child_ids_)
        {
            if (child_id >= m_impl->level_visuals.size())
            {
                visual_valid = false;
                break;
            }
            try
            {
                visual->children_.push_back(m_impl->level_visuals[child_id]);
            }
            catch (...)
            {
                visual_valid = false;
                break;
            }
            referenced[child_id] = true;
        }
        visual->linked_child_ids_.clear();
        if (visual->children_.empty())
            visual_valid = false;
        if (!visual_valid)
            break;
    }
    if (visual_valid)
    {
        std::vector<u8> visit_state(m_impl->level_visuals.size(), 0);
        std::function<bool(std::size_t, u32)> acyclic = [&](std::size_t visual_index, u32 depth)
        {
            if (depth > 64 || visit_state[visual_index] == 1)
                return false;
            if (visit_state[visual_index] == 2)
                return true;
            visit_state[visual_index] = 1;
            for (u32 child_id : linked_children[visual_index])
            {
                if (!acyclic(child_id, depth + 1))
                    return false;
            }
            visit_state[visual_index] = 2;
            return true;
        };
        for (std::size_t visual_index = 0;
            visual_index < m_impl->level_visuals.size() && visual_valid; ++visual_index)
        {
            visual_valid = acyclic(visual_index, 0);
        }
    }
    if (!visual_valid)
    {
        level_Unload();
        return;
    }
    try
    {
        for (std::size_t index = 0; index < m_impl->level_visuals.size(); ++index)
        {
            if (!referenced[index])
                m_impl->level_roots.push_back(m_impl->level_visuals[index]);
        }
    }
    catch (...)
    {
        level_Unload();
        return;
    }

    bool sectors_valid = true;
    try
    {
        const u32 portal_bytes = level->find_chunk(fsL_PORTALS);
        sectors_valid = portal_bytes % sizeof(R5LevelPortalDisk) == 0;
        if (sectors_valid)
        {
            const std::size_t portal_count = portal_bytes / sizeof(R5LevelPortalDisk);
            m_impl->level_portals.resize(portal_count);
            for (std::size_t index = 0; index < portal_count; ++index)
            {
                R5LevelPortalDisk source = {};
                level->r(&source, sizeof(source));
                R5LevelPortal& portal = m_impl->level_portals[index];
                portal.sector_front = source.sector_front;
                portal.sector_back = source.sector_back;
                portal.vertices = source.vertices;
                sectors_valid = source.vertices.size() >= 3 && source.vertices.size() <= 6;
                if (!sectors_valid)
                    break;

                Fbox bounds;
                bounds.invalidate();
                for (const Fvector& vertex : portal.vertices)
                    bounds.modify(vertex);
                bounds.getsphere(portal.sphere.P, portal.sphere.R);

                Fvector normal;
                normal.set(0.f, 0.f, 0.f);
                u32 normal_count = 0;
                for (u32 vertex = 2; vertex < portal.vertices.size(); ++vertex)
                {
                    Fvector triangle_normal;
                    triangle_normal.mknormal_non_normalized(
                        portal.vertices[0], portal.vertices[vertex - 1], portal.vertices[vertex]);
                    const float magnitude = triangle_normal.magnitude();
                    if (magnitude <= EPS_S)
                        continue;
                    normal.add(triangle_normal.div(magnitude));
                    ++normal_count;
                }
                sectors_valid = normal_count != 0;
                if (!sectors_valid)
                    break;
                normal.div(static_cast<float>(normal_count));
                portal.plane.build(portal.vertices[0], normal);
            }
        }

        IReader* sectors = sectors_valid ? level->open_chunk(fsL_SECTORS) : nullptr;
        sectors_valid = sectors != nullptr;
        if (sectors)
        {
            for (u32 index = 0;; ++index)
            {
                IReader* sector_reader = sectors->open_chunk(index);
                if (!sector_reader)
                    break;
                auto sector = std::make_unique<R5LevelSector>();
                sector->id = index;
                const u32 root_bytes = sector_reader->find_chunk(fsP_Root);
                sectors_valid = root_bytes == sizeof(u32);
                if (sectors_valid)
                {
                    const u32 root_id = sector_reader->r_u32();
                    sectors_valid = root_id < m_impl->level_visuals.size();
                    if (sectors_valid)
                        sector->root = m_impl->level_visuals[root_id];
                }
                const u32 portal_id_bytes =
                    sectors_valid ? sector_reader->find_chunk(fsP_Portals) : 0;
                sectors_valid = sectors_valid && (portal_id_bytes & 1u) == 0;
                if (sectors_valid)
                {
                    sector->portals.resize(portal_id_bytes / sizeof(u16));
                    for (u16& portal_id : sector->portals)
                    {
                        portal_id = sector_reader->r_u16();
                        if (portal_id >= m_impl->level_portals.size())
                        {
                            sectors_valid = false;
                            break;
                        }
                    }
                }
                sector_reader->close();
                if (!sectors_valid)
                    break;
                m_impl->level_sectors.push_back(std::move(sector));
            }
            sectors->close();
        }
        sectors_valid = sectors_valid && !m_impl->level_sectors.empty();
        for (const R5LevelPortal& portal : m_impl->level_portals)
        {
            if (portal.sector_front >= m_impl->level_sectors.size() ||
                portal.sector_back >= m_impl->level_sectors.size())
            {
                sectors_valid = false;
                break;
            }
        }
        if (sectors_valid && !m_impl->level_portals.empty())
        {
            CDB::Collector collector;
            for (u32 portal_id = 0; portal_id < m_impl->level_portals.size(); ++portal_id)
            {
                const R5LevelPortal& portal = m_impl->level_portals[portal_id];
                for (u32 vertex = 2; vertex < portal.vertices.size(); ++vertex)
                {
                    collector.add_face_packed_D(portal.vertices[0], portal.vertices[vertex - 1],
                        portal.vertices[vertex], portal_id);
                }
            }
            if (collector.getTS() < 2)
            {
                Fvector first;
                Fvector second;
                Fvector third;
                first.set(-20000.f, -20000.f, -20000.f);
                second.set(-20001.f, -20001.f, -20001.f);
                third.set(-20002.f, -20002.f, -20002.f);
                collector.add_face_packed_D(first, second, third, 0);
            }
            m_impl->level_portal_model = std::make_unique<CDB::MODEL>();
            m_impl->level_portal_model->build(collector.getV(), static_cast<int>(collector.getVS()),
                collector.getT(),
                static_cast<int>(collector.getTS()));
        }
    }
    catch (...)
    {
        sectors_valid = false;
    }

    if (m_impl->level_roots.empty() || !sectors_valid)
    {
        Msg("! R5 level load: sector/portal parse failed sectors=%zu portals=%zu",
            m_impl->level_sectors.size(), m_impl->level_portals.size());
        FlushLog();
        level_Unload();
    }
    else
    {
        std::size_t static_light_count = 0;
        IReader* lights = level->open_chunk(fsL_LIGHT_DYNAMIC);
        if (lights)
        {
            const u32 element_size = sizeof(u32) + sizeof(R5LevelLightRecord);
            if (lights->length() % element_size == 0)
            {
                const u32 light_count = lights->length() / element_size;
                m_impl->level_static_lights.reserve(light_count);
                for (u32 index = 0; index < light_count; ++index)
                {
                    const u32 controller = lights->r_u32();
                    R5LevelLightRecord source;
                    lights->r(&source, sizeof(source));
                    (void)controller;
                    if (source.type == D3DLIGHT_DIRECTIONAL)
                        continue;
                    ref_light light = light_create();
                    if (!light)
                        continue;
                    Fvector direction;
                    Fvector right;
                    direction.set(0.f, 0.f, -1.f);
                    right.set(1.f, 0.f, 0.f);
                    light->set_type(IRender_Light::POINT);
                    light->set_shadow(true);
                    light->set_position(source.position);
                    light->set_rotation(direction, right);
                    light->set_range(source.range);
                    light->set_color(source.diffuse);
                    static_cast<R5Light*>(light._get())->set_level_light();
                    light->set_active(true);
                    m_impl->level_static_lights.push_back(light);
                    ++static_light_count;
                }
            }
            else
            {
                Msg("! R5 level load: dynamic-light chunk has invalid size=%u", lights->length());
            }
            lights->close();
        }
        load_hemi_lights();
        load_effect_images();
        // The game creates these displays when it first shows the device.
        for (const char* texture : {"ui\\ui_actor_sleep_screen", "ui\\ui_ingame2_common",
                 "ui\\items\\ui_detector_rf", "ui\\items\\ui_detector_rfproxy",
                 "ui\\items\\ui_dosimeter"})
        {
            r5_request_effect_texture(texture);
        }
        load_requested_effect_textures();
        if (!load_rain_splash_resource())
        {
            Msg("! R5 level load: rain splash resource upload failed");
            FlushLog();
            level_Unload();
            return;
        }
        if (!load_detail_resources())
        {
            Msg("! R5 level load: detail resource upload failed");
            FlushLog();
            level_Unload();
            return;
        }
        Msg("* R5 level load: success visuals=%zu roots=%zu sectors=%zu "
            "portals=%zu meshes=%zu static_lights=%zu detail_models=%zu",
            m_impl->level_visuals.size(), m_impl->level_roots.size(), m_impl->level_sectors.size(),
            m_impl->level_portals.size(), m_impl->level_mesh_cache.size(), static_light_count,
            m_impl->detail_resources.size());
        FlushLog();
        // Every level visual now owns a slice of an uploaded cached mesh. The
        // raw level.geom buffers are only an upload source and otherwise keep
        // a second full CPU copy alive for the entire level.
        std::vector<Impl::LevelVertexBuffer>().swap(m_impl->level_vertex_buffers);
        std::vector<Impl::LevelIndexBuffer>().swap(m_impl->level_index_buffers);
    }
}

// CLight_DB::LoadHemi of R4.
void R5RenderInterface::load_hemi_lights()
{
    string_path path;
    if (!FS.exist(path, "$level$", "build.lights"))
        return;
    IReader* file = FS.r_open(path);
    if (!file)
        return;
    if (IReader* lights = file->open_chunk(1))
    {
        constexpr u16 point = 1; // D3DLIGHT_POINT; LegacyD3D9Formats.h lacks it.
        const std::size_t count = lights->length() / sizeof(R_Light);
        for (std::size_t index = 0; index != count; ++index)
        {
            R_Light source;
            lights->r(&source, sizeof(source));
            if (source.type != point)
                continue;
            m_impl->level_hemi_lights.push_back(std::make_unique<R5HemiLight>(source));
            m_impl->level_hemi_lights.back()->set_active(true);
        }
        lights->close();
    }
    FS.r_close(file);
    Msg("* R5 level load: lamps for moving objects=%zu", m_impl->level_hemi_lights.size());
}

void R5RenderInterface::level_Unload()
{
    m_impl->device.forget_save_picture();
    clear_static_wallmarks();
    // The objects of the level are gone, so nothing can still use their models.
    destroy_pooled_models();
    unload_rain_splash_resource();
    unload_detail_resources();
    m_impl->level_static_lights.clear();
    m_impl->level_hemi_lights.clear();
    m_impl->effect_materials.clear();
    m_impl->visible_light_spatials.clear();
    m_impl->frame_lights.clear();
    m_impl->local_lights.clear();
    m_impl->local_light_views.clear();
    m_impl->shadow_map_cache.clear();
    m_impl->light_textures.clear();
    m_impl->skeletal_geometry_scratch.clear();
    m_impl->static_collection_active = false;
    m_impl->static_frustum = nullptr;
    m_impl->static_visits.clear();
    m_impl->level_sectors.clear();
    m_impl->level_portals.clear();
    m_impl->level_portal_model.reset();
    m_impl->level_roots.clear();
    const auto visuals = m_impl->level_visuals;
    m_impl->level_visuals.clear();
    for (R5RenderVisual* visual : visuals)
    {
        if (!visual || !m_impl->owns_visual_address(visual))
            continue;
        R5RenderVisual* owned = visual;
        const bool destroyed = destroy_visual(owned);
        R_ASSERT2(destroyed, "R5 level visual destruction failed");
    }
    for (Impl::LevelTreeMesh& tree : m_impl->level_tree_meshes)
    {
        if (!valid_handle_value(tree.mesh))
            continue;
        MeshHandle mesh = tree.mesh;
        const bool destroyed = destroy_static_mesh(mesh);
        R_ASSERT2(destroyed, "R5 tree mesh destruction failed");
    }
    m_impl->level_tree_meshes.clear();
    m_impl->level_slide_windows.clear();
    m_impl->level_mesh_cache.clear();
    if (valid_handle_value(m_impl->level_sampled_mesh))
    {
        const std::size_t mesh_index = m_impl->mesh_entry_index(m_impl->level_sampled_mesh);
        if (mesh_index < m_impl->meshes.size() && m_impl->meshes[mesh_index].geometry_count == 0)
        {
            MeshHandle unused = m_impl->level_sampled_mesh;
            const bool destroyed = destroy_static_mesh(unused);
            R_ASSERT2(destroyed, "R5 unused shared level mesh destruction failed");
        }
        m_impl->level_sampled_mesh = {};
    }
    if (valid_handle_value(m_impl->level_deferred_static_lmh_mesh))
    {
        const std::size_t mesh_index =
            m_impl->mesh_entry_index(m_impl->level_deferred_static_lmh_mesh);
        if (mesh_index < m_impl->meshes.size() && m_impl->meshes[mesh_index].geometry_count == 0)
        {
            MeshHandle unused = m_impl->level_deferred_static_lmh_mesh;
            const bool destroyed = destroy_static_mesh(unused);
            R_ASSERT2(destroyed, "R5 unused deferred-static shared level mesh destruction failed");
        }
        m_impl->level_deferred_static_lmh_mesh = {};
    }
    if (valid_handle_value(m_impl->light_sphere_mesh))
    {
        MeshHandle sphere = m_impl->light_sphere_mesh;
        const bool destroyed = destroy_static_mesh(sphere);
        R_ASSERT2(destroyed, "R5 light sphere destruction failed");
        m_impl->light_sphere_mesh = {};
        m_impl->light_sphere_slice = {};
    }
    if (valid_handle_value(m_impl->light_cone_mesh))
    {
        MeshHandle cone = m_impl->light_cone_mesh;
        const bool destroyed = destroy_static_mesh(cone);
        R_ASSERT2(destroyed, "R5 light cone destruction failed");
        m_impl->light_cone_mesh = {};
        m_impl->light_cone_slice = {};
    }
    m_impl->level_vertex_buffers.clear();
    m_impl->level_index_buffers.clear();
    m_impl->level_materials.clear();
    for (auto& material : m_impl->materials)
    {
        if (material.record && material.texture_index < m_impl->world_textures.size() &&
            m_impl->world_textures[material.texture_index].source_generation ==
                m_impl->level_generation)
        {
            material.release_requested = true;
        }
    }
    m_impl->unloading_level = true;
    const bool collected = m_impl->collect_released_resources();
    m_impl->unloading_level = false;
    R_ASSERT2(collected, "R5 level-local resource collection failed");
}

HRESULT R5RenderInterface::shader_compile(LPCSTR, DWORD const*, UINT, LPCSTR, LPCSTR, DWORD,
    void*& result)
{
    result = nullptr;
    unsupported("shader_compile");
    return E_NOTIMPL;
}

LPCSTR R5RenderInterface::getShaderPath()
{
    unsupported("getShaderPath");
    return nullptr;
}

IRender_Sector* R5RenderInterface::getSector(int id)
{
    return id >= 0 && static_cast<std::size_t>(id) < m_impl->level_sectors.size()
               ? m_impl->level_sectors[static_cast<std::size_t>(id)].get()
               : nullptr;
}
IRenderVisual* R5RenderInterface::getVisual(int id)
{
    return id >= 0 && static_cast<std::size_t>(id) < m_impl->level_visuals.size()
               ? m_impl->level_visuals[static_cast<std::size_t>(id)]
               : nullptr;
}
IRender_Sector* R5RenderInterface::detectSector(const Fvector& position)
{
    if (!g_pGameLevel || m_impl->level_sectors.empty())
        return nullptr;

    CDB::MODEL* model = g_pGameLevel->ObjectSpace.GetStaticModel();
    CDB::TRI* triangles = g_pGameLevel->ObjectSpace.GetStaticTris();
    if (!model || !triangles || model->get_tris_count() <= 0)
        return nullptr;

    const auto detect_in_direction = [&](const Fvector& direction) -> R5LevelSector*
    {
        int portal_triangle = -1;
        float portal_range = 500.f;
        if (m_impl->level_portal_model)
        {
            m_impl->sector_collider.ray_options(CDB::OPT_ONLYNEAREST);
            m_impl->sector_collider.ray_query(m_impl->level_portal_model.get(), position, direction,
                portal_range);
            if (m_impl->sector_collider.r_count() != 0)
            {
                const CDB::RESULT& result = *m_impl->sector_collider.r_begin();
                portal_triangle = result.id;
                portal_range = result.range;
            }
        }

        int geometry_triangle = -1;
        float geometry_range = portal_range;
        m_impl->sector_collider.ray_options(CDB::OPT_ONLYNEAREST);
        m_impl->sector_collider.ray_query(model, position, direction, geometry_range);
        if (m_impl->sector_collider.r_count() != 0)
        {
            const CDB::RESULT& result = *m_impl->sector_collider.r_begin();
            geometry_triangle = result.id;
            geometry_range = result.range;
        }

        const bool use_portal =
            portal_triangle >= 0 && (geometry_triangle < 0 || portal_range <= geometry_range + EPS);
        if (use_portal)
        {
            const CDB::TRI* portal_triangles = m_impl->level_portal_model->get_tris();
            if (!portal_triangles ||
                portal_triangle >= m_impl->level_portal_model->get_tris_count())
                return nullptr;
            const u32 portal_id = portal_triangles[portal_triangle].dummy;
            if (portal_id >= m_impl->level_portals.size())
                return nullptr;
            const R5LevelPortal& portal = m_impl->level_portals[portal_id];
            const u32 sector_id =
                portal.plane.classify(position) > 0.f ? portal.sector_front : portal.sector_back;
            return sector_id < m_impl->level_sectors.size() ? m_impl->level_sectors[sector_id].get()
                                                            : nullptr;
        }
        if (geometry_triangle < 0 || geometry_triangle >= model->get_tris_count())
            return nullptr;
        const u32 sector_id = triangles[geometry_triangle].sector;
        return sector_id < m_impl->level_sectors.size() ? m_impl->level_sectors[sector_id].get()
                                                        : nullptr;
    };

    for (float direction_y : {-1.f, 1.f})
    {
        Fvector direction;
        direction.set(0.f, direction_y, 0.f);
        if (R5LevelSector* sector = detect_in_direction(direction))
            return sector;
    }
    return nullptr;
}

IRender_Target* R5RenderInterface::getTarget()
{
    return m_impl->device.render_target();
}

void R5RenderInterface::set_Transform(Fmatrix* transform)
{
    R_ASSERT(transform);
    if (transform)
        m_impl->model = *transform;
}

void R5RenderInterface::set_HUD(BOOL value)
{
    m_impl->hud = value;
}
BOOL R5RenderInterface::get_HUD()
{
    return m_impl->hud;
}
void R5RenderInterface::set_CamAttached(BOOL value)
{
    m_impl->camera_attached = value;
}
BOOL R5RenderInterface::get_CamAttached()
{
    return m_impl->camera_attached;
}
void R5RenderInterface::set_Invisible(BOOL value)
{
    m_impl->invisible = value;
}
void R5RenderInterface::flush()
{
}
void R5RenderInterface::set_Object(IRenderable* object)
{
    m_impl->object = object;
    m_impl->object_light.reset();
}

std::uint32_t R5RenderInterface::current_object_light()
{
    // A ray takes a few microseconds, and one trace casts r2_dhemi_count of them.
    // Beyond this count, objects only smooth their last light until a later
    // frame. R4 has no limit.
    constexpr std::uint32_t max_traces = 32;
    if (!m_impl->object)
        return 0;
    if (!m_impl->object_light)
    {
        const auto begin = std::chrono::steady_clock::now();
        bool traced = false;
        const std::optional<R5ObjectLight> light = r5_object_light(
            *m_impl->object,
            m_impl->object_may_trace && m_impl->object_traces < max_traces, traced);
        m_impl->object_traces += traced;
        m_impl->object_light = 0;
        if (light)
        {
            m_impl->object_light = static_cast<std::uint32_t>(m_impl->object_lights.size());
            m_impl->object_lights.push_back(*light);
        }
        m_impl->object_light_ms += std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - begin).count();
    }
    return *m_impl->object_light;
}

void R5RenderInterface::begin_object_lights(const xr_vector<ISpatial*>& visible)
{
    const auto begin = std::chrono::steady_clock::now();
    m_impl->object = nullptr;
    m_impl->object_light.reset();
    m_impl->object_traces = 0;
    m_impl->object_lights.assign(1, {});
    const float* sun = m_impl->frame_environment.sun_direction;
    r5_set_object_sun_direction(Fvector().set(sun[0], sun[1], sun[2]));
    // R4 also traces the viewer, and one more object in turn, in every frame.
    if (CObject* viewer = g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr)
    {
        r5_trace_object_light(*viewer);
        bool traced = false;
        if (const auto light = r5_object_light(*viewer, true, traced))
            m_impl->object_lights.front() = *light;
    }
    if (!visible.empty())
    {
        IRenderable* next =
            visible[m_impl->object_trace_turn++ % visible.size()]->dcast_Renderable();
        if (next)
            r5_trace_object_light(*next);
    }
    m_impl->object_light_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - begin).count();
}
void R5RenderInterface::add_Occluder(Fbox2&)
{
    if (m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        fail_world_collection();
}

void R5RenderInterface::add_Visual(IRenderVisual* visual)
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting)
        return;
    if (m_impl->invisible)
        return;
    R5RenderVisual* owned_visual = dynamic_cast<R5RenderVisual*>(visual);
    if (!owned_visual || !owned_visual->belongs_to(*this, m_impl->owner_token))
    {
        m_impl->report_omission_once("missing or foreign visual");
        return;
    }

    if (m_impl->camera_attached && !m_impl->hud)
    {
        m_impl->report_omission_once("camera-attached visual outside the HUD");
        return;
    }
    const RenderDomain domain = m_impl->camera_attached
                                    ? RenderDomain::CameraAttachedHud
                                    : (m_impl->hud ? RenderDomain::Hud : RenderDomain::World);
    const std::size_t first = m_impl->world_queue_size;
    collect_visual_or_omit(owned_visual, snapshot_matrix(m_impl->model), domain, 0);
    if (m_impl->world_queue_size != first)
    {
        std::fill(m_impl->world_queue_object_light.begin() + first,
            m_impl->world_queue_object_light.begin() + m_impl->world_queue_size,
            current_object_light());
    }
}

void R5RenderInterface::add_Geometry(IRenderVisual* visual)
{
    add_Visual(visual);
}
void R5RenderInterface::add_StaticWallmark(const wm_shader& shader, const Fvector& contact,
    float size, CDB::TRI* triangle, Fvector* vertices)
{
    wm_shader& source = const_cast<wm_shader&>(shader);
    if (const auto* ui_shader = dynamic_cast<const R5UIShader*>(&*source))
        add_static_wallmark(ui_shader->texture_name(), contact, size, triangle, vertices, 0.f, false,
            ::Random.randF(-20.f, 20.f));
}
void R5RenderInterface::add_StaticWallmark(IWallMarkArray* array, const Fvector& contact, float size,
    CDB::TRI* triangle, Fvector* vertices, float lifetime, bool ignore_range, bool random_rotation)
{
    add_StaticWallmark(array, contact, size, triangle, vertices, lifetime, ignore_range,
        random_rotation ? ::Random.randF(-20.f, 20.f) : 0.f);
}
void R5RenderInterface::add_StaticWallmark(IWallMarkArray* array, const Fvector& contact, float size,
    CDB::TRI* triangle, Fvector* vertices, float lifetime, bool ignore_range, float rotation)
{
    if (array)
        add_static_wallmark(xray::render::r5::r5_random_wallmark_texture(*array), contact, size,
            triangle, vertices, lifetime, ignore_range, rotation);
}
void R5RenderInterface::add_static_wallmark(const shared_str& texture, const Fvector& contact,
    float size, CDB::TRI* triangle, const Fvector* vertices, float lifetime, bool ignore_range,
    float rotation) noexcept
{
    if (!texture.size() || !triangle || !vertices || !finite_vector(contact) || !(size > EPS_L) ||
        !g_pGameLevel ||
        (!ignore_range &&
            contact.distance_to_sqr(Device.vCameraPosition) > _sqr(wallmark_range_static)))
    {
        return;
    }
    try
    {
        // Physics may add wallmarks in parallel with rendering.
        const std::lock_guard lock(m_impl->wallmark_mutex);
        decltype(m_impl->static_wallmarks)::Mark mark;
        if (!m_impl->wallmark_projector.project(
                *triangle, vertices, contact, size, rotation, mark.vertices))
        {
            return;
        }
        Fbox bounds;
        bounds.invalidate();
        for (const auto& vertex : mark.vertices)
            bounds.modify(vertex.position[0], vertex.position[1], vertex.position[2]);
        Fvector center;
        bounds.getsphere(center, mark.radius);
        mark.center = {center.x, center.y, center.z};
        mark.texture = texture;
        mark.start_time = Device.fTimeGlobal;
        mark.lifetime = lifetime != 0.f ? lifetime : ps_r__WallmarkTTL * 15.f;
        m_impl->static_wallmarks.add(std::move(mark));
    }
    catch (...)
    {
        // Out of memory. The report list belongs to the render thread.
    }
}
void R5RenderInterface::clear_static_wallmarks()
{
    const std::lock_guard lock(m_impl->wallmark_mutex);
    m_impl->static_wallmarks.clear();
}
void R5RenderInterface::add_SkeletonWallmark(const Fmatrix* transform, IKinematics* kinematics,
    IWallMarkArray* array, const Fvector& start, const Fvector& direction, float size,
    float lifetime, bool ignore_range)
{
    auto* const skeleton = dynamic_cast<R5SkeletalVisual*>(kinematics);
    if (!transform || !skeleton || !array || !(size > EPS_L) ||
        (!ignore_range &&
            transform->c.distance_to_sqr(Device.vCameraPosition) > _sqr(wallmark_range_skeleton)))
    {
        return;
    }
    const shared_str texture = xray::render::r5::r5_random_wallmark_texture(*array);
    if (!texture.size())
        return;
    try
    {
        const std::lock_guard lock(m_impl->wallmark_mutex);
        skeleton->add_wallmark(*transform, start, direction, texture, size,
            lifetime != 0.f ? lifetime : ps_r__WallmarkTTL);
    }
    catch (...)
    {
        // Out of memory. The report list belongs to the render thread.
    }
}

std::shared_ptr<const SampledOpaqueMaterialRecord> R5RenderInterface::acquire_world_material(
    LPCSTR shader, LPCSTR texture, bool lod) noexcept
{
    std::string canonical_shader;
    std::string canonical_texture;
    std::string canonical_lightmap;
    std::string texture_list = texture ? texture : "";
    std::ranges::transform(texture_list, texture_list.begin(),
        [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    const std::string primary_texture(xray::render::r5::r4_listed_texture(texture_list, 0));
    // An LOD's second texture is its packed normal and hemisphere atlas, not a
    // lightmap.
    const std::string secondary_texture(lod ?
        xray::render::r5::r4_listed_texture(texture_list, 1) :
        xray::render::r5::r4_hemisphere_lightmap(texture_list));
    if (!canonical_world_name(shader, canonical_shader, false) ||
        !canonical_world_name(primary_texture.c_str(), canonical_texture, true))
    {
        return {};
    }
    if (!secondary_texture.empty() &&
        !canonical_world_name(secondary_texture.c_str(), canonical_lightmap, true))
        canonical_lightmap.clear();
    if (const auto water = xray::render::r5::r5_water_kind(canonical_shader))
    {
        canonical_texture = xray::render::r5::r5_water_texture(*water);
        canonical_lightmap.clear();
    }
    // A model can need a material before the first level loads the recipes.
    if (m_impl->r4_material_recipes.empty())
        load_r4_material_recipes(m_impl->r4_material_recipes);
    R4MaterialRecipe recipe = R4MaterialRecipe::Opaque;
    const R4MaterialRecipeData* recipe_data = nullptr;
    const auto recipe_entry = m_impl->r4_material_recipes.find(canonical_shader);
    if (recipe_entry != m_impl->r4_material_recipes.end())
    {
        recipe_data = &recipe_entry->second;
        recipe = recipe_data->recipe;
    }
    R4SurfaceLighting lighting;
    R4EmissiveRecipe emissive_recipe;
    if (r4_emissive_recipe(canonical_shader, emissive_recipe))
    {
        recipe = R4MaterialRecipe::Emissive;
        lighting.emissive_light = r4_emissive_light(emissive_recipe);
    }
    if (lod)
        recipe = R4MaterialRecipe::Lod;
    string_path resolved_path;
    bool level_local = false;
    if (!resolve_world_texture_path(canonical_texture, resolved_path, level_local))
        return {};
    const std::uint64_t source_generation = level_local ? m_impl->level_generation : 0;
    if (!m_impl->collect_released_resources())
        return {};

    for (auto& entry : m_impl->materials)
    {
        if (!entry.record || entry.shader_identity != canonical_shader ||
            entry.texture_identity != canonical_texture ||
            entry.lightmap_identity != canonical_lightmap ||
            entry.texture_index >= m_impl->world_textures.size() ||
            m_impl->world_textures[entry.texture_index].source_generation != source_generation ||
            entry.backend_retention_released || entry.backend_material_destroyed)
        {
            continue;
        }
        entry.release_requested = false;
        return entry.record;
    }

    const R4TextureDescription description = read_r4_texture_description(canonical_texture);
    lighting.thm_material = description.material;

    TextureHandle texture_handle;
    SampledImageInfo image;
    std::size_t texture_index = m_impl->world_textures.size();
    for (std::size_t index = 0; index < m_impl->world_textures.size(); ++index)
    {
        if (m_impl->world_textures[index].canonical_name == canonical_texture &&
            m_impl->world_textures[index].source_generation == source_generation)
        {
            texture_index = index;
            texture_handle = m_impl->world_textures[index].handle;
            if (!m_impl->device.sampled_image_info(texture_handle, image))
                return {};
            m_impl->world_textures[index].image = image;
            break;
        }
    }

    bool new_texture = false;
    if (!valid_handle_value(texture_handle))
    {
        ++m_impl->texture_upload_count;
        if (m_impl->texture_upload_count <= 16 || (m_impl->texture_upload_count & 31u) == 0)
        {
            Msg("* R5 texture requests: count=%zu prepared_payload_mb=%llu cached=%zu "
                "generation=%llu latest='%s'",
                m_impl->texture_upload_count,
                static_cast<unsigned long long>(m_impl->texture_upload_bytes / (1024 * 1024)),
                m_impl->world_textures.size(), static_cast<unsigned long long>(source_generation),
                canonical_texture.c_str());
            FlushLog();
        }
        texture_handle = m_impl->request_dds_sampled_image(resolved_path, false);
        if (!valid_handle_value(texture_handle) ||
            !m_impl->device.sampled_image_info(texture_handle, image))
        {
            if (valid_handle_value(texture_handle))
                m_impl->device.destroy_sampled_image(texture_handle);
            return {};
        }
        new_texture = true;
    }

    TextureHandle lightmap_handle;
    SampledImageInfo lightmap_image;
    std::size_t lightmap_texture_index = m_impl->world_textures.size();
    std::uint64_t lightmap_source_generation = 0;
    bool new_lightmap = false;
    if (!canonical_lightmap.empty())
    {
        string_path lightmap_path;
        bool lightmap_level_local = false;
        if (!resolve_world_texture_path(canonical_lightmap, lightmap_path, lightmap_level_local))
            canonical_lightmap.clear();
        else
        {
            lightmap_source_generation = lightmap_level_local ? m_impl->level_generation : 0;
            for (std::size_t index = 0; index < m_impl->world_textures.size(); ++index)
            {
                if (m_impl->world_textures[index].canonical_name == canonical_lightmap &&
                    m_impl->world_textures[index].source_generation ==
                        lightmap_source_generation)
                {
                    lightmap_texture_index = index;
                    lightmap_handle = m_impl->world_textures[index].handle;
                    if (!m_impl->device.sampled_image_info(lightmap_handle, lightmap_image))
                    {
                        if (new_texture)
                            m_impl->device.destroy_sampled_image(texture_handle);
                        return {};
                    }
                    m_impl->world_textures[index].image = lightmap_image;
                    break;
                }
            }
            if (!valid_handle_value(lightmap_handle))
            {
                ++m_impl->texture_upload_count;
                lightmap_handle = m_impl->request_dds_sampled_image(
                    lightmap_path, false);
                if (valid_handle_value(lightmap_handle) &&
                    m_impl->device.sampled_image_info(lightmap_handle, lightmap_image))
                {
                    new_lightmap = true;
                }
                else
                    lightmap_handle = {};
            }
            if (!valid_handle_value(lightmap_handle))
                canonical_lightmap.clear();
        }
    }
    if (!secondary_texture.empty() && canonical_lightmap.empty() &&
        m_impl->reported_materials.insert(secondary_texture).second)
    {
        Msg("! R5 cannot load the lightmap '%s' (shader '%s', texture '%s')",
            secondary_texture.c_str(), canonical_shader.c_str(), canonical_texture.c_str());
    }

    struct PendingSurfaceTexture
    {
        std::string canonical_name;
        TextureHandle handle;
        SampledImageInfo image;
        std::uint64_t source_generation = 0;
        bool owns_handle = false;
    };
    std::array<PendingSurfaceTexture, R4MaterialTextureCount> pending_surface_textures = {};
    R4MaterialTextures surface_textures;
    const auto rollback_surface_textures = [&]() noexcept
    {
        bool destroyed = true;
        for (const PendingSurfaceTexture& pending : pending_surface_textures)
        {
            if (pending.owns_handle && valid_handle_value(pending.handle))
                destroyed = m_impl->device.destroy_sampled_image(pending.handle) && destroyed;
        }
        return destroyed;
    };
    const auto rollback_unpublished_textures = [&]() noexcept
    {
        bool destroyed = rollback_surface_textures();
        if (new_lightmap)
            destroyed = m_impl->device.destroy_sampled_image(lightmap_handle) && destroyed;
        if (new_texture)
            destroyed = m_impl->device.destroy_sampled_image(texture_handle) && destroyed;
        return destroyed;
    };
    std::array<std::string, R4MaterialTextureCount> names;
    const std::uint32_t ordered_flags =
        xray::render::r5::r5_ordered_shader_flags(canonical_shader);
    if (recipe == R4MaterialRecipe::Terrain)
    {
        if (!recipe_data)
        {
            rollback_unpublished_textures();
            return {};
        }
        if (description.detail_scale <= 0.f)
        {
            rollback_unpublished_textures();
            return {};
        }
        names[r4_terrain_mask_texture_index] = canonical_texture + "_mask";
        for (std::size_t layer = 0; layer < recipe_data->terrain_layers.size(); ++layer)
        {
            names[r4_terrain_detail_texture_first + layer] = recipe_data->terrain_layers[layer];
            names[r4_terrain_normal_texture_first + layer] =
                recipe_data->terrain_layers[layer] + "_bump";
        }
    }
    else if (xray::render::r5::r5_needs_baked_light(ordered_flags))
    {
        if (!canonical_lightmap.empty())
        {
            names[static_cast<std::size_t>(R4SurfaceTexture::Light)] =
                xray::render::r5::r4_listed_texture(texture_list, 1);
        }
    }
    else if (recipe != R4MaterialRecipe::Emissive && recipe != R4MaterialRecipe::Lod &&
        ordered_flags == 0 &&
        !(recipe_data && xray::render::r5::r5_forward_only_shader(
              canonical_shader, recipe_data->priority)))
    {
        // R4 uber_deffer.
        const auto name = [&names](R4SurfaceTexture kind) -> std::string&
        { return names[static_cast<std::size_t>(kind)]; };
        name(R4SurfaceTexture::Bump) = description.bump;
        if (!description.bump.empty())
            name(R4SurfaceTexture::BumpError) = description.bump + "#";
        name(R4SurfaceTexture::Detail) = description.detail;
        // Without a bump map R4 uses only the color of the detail texture.
        if (!description.bump.empty() && !description.detail.empty() && description.detail_bump &&
            ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP))
        {
            std::string canonical_detail;
            if (canonical_world_name(description.detail.c_str(), canonical_detail, true))
            {
                const std::string bump = read_r4_texture_description(canonical_detail).bump;
                name(R4SurfaceTexture::DetailBump) = bump;
                if (!bump.empty())
                    name(R4SurfaceTexture::DetailBumpError) = bump + "#";
            }
        }
    }
    if (description.detail_scale > 0.f)
        surface_textures.detail_scale = description.detail_scale;
    const bool required = recipe == R4MaterialRecipe::Terrain;
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        if (!required && names[index].empty())
            continue;
        PendingSurfaceTexture& pending = pending_surface_textures[index];
        string_path path;
        bool level_local_texture = false;
        if (!canonical_world_name(names[index].c_str(), pending.canonical_name, true) ||
            !resolve_world_texture_path(pending.canonical_name, path, level_local_texture))
        {
            if (!required)
                continue;
            rollback_unpublished_textures();
            return {};
        }
        pending.source_generation = level_local_texture ? m_impl->level_generation : 0;
        for (auto& world_texture : m_impl->world_textures)
        {
            if (world_texture.canonical_name == pending.canonical_name &&
                world_texture.source_generation == pending.source_generation)
            {
                pending.handle = world_texture.handle;
                if (!m_impl->device.sampled_image_info(pending.handle, pending.image))
                {
                    rollback_unpublished_textures();
                    return {};
                }
                world_texture.image = pending.image;
                break;
            }
        }
        if (!valid_handle_value(pending.handle))
        {
            for (std::size_t previous = 0; previous < index; ++previous)
            {
                const PendingSurfaceTexture& candidate = pending_surface_textures[previous];
                if (candidate.canonical_name == pending.canonical_name &&
                    candidate.source_generation == pending.source_generation)
                {
                    pending.handle = candidate.handle;
                    pending.image = candidate.image;
                    break;
                }
            }
        }
        if (!valid_handle_value(pending.handle))
        {
            ++m_impl->texture_upload_count;
            pending.handle = m_impl->request_dds_sampled_image(path, false);
            if (!valid_handle_value(pending.handle) ||
                !m_impl->device.sampled_image_info(pending.handle, pending.image))
            {
                if (valid_handle_value(pending.handle))
                    m_impl->device.destroy_sampled_image(pending.handle);
                pending.handle = {};
                if (!required)
                    continue;
                rollback_unpublished_textures();
                return {};
            }
            pending.owns_handle = true;
        }
        surface_textures.handles[index] = pending.handle;
    }
    try
    {
        std::size_t additional_textures = (new_texture ? 1u : 0u) + (new_lightmap ? 1u : 0u);
        for (const PendingSurfaceTexture& pending : pending_surface_textures)
        {
            if (pending.owns_handle)
                ++additional_textures;
        }
        m_impl->world_textures.reserve(m_impl->world_textures.size() + additional_textures);
    }
    catch (...)
    {
        rollback_unpublished_textures();
        return {};
    }

    const SampledOpaqueMaterialHandle handle = m_impl->device.create_sampled_opaque_material(
        texture_handle, lightmap_handle, recipe, surface_textures, lighting);
    if (!valid_handle_value(handle))
    {
        rollback_unpublished_textures();
        return {};
    }
    const WorldPipelineHandle pipeline = m_impl->device.bootstrap_sampled_opaque_pipeline();
    auto material =
        publish_sampled_opaque_material(handle, texture_handle, lightmap_handle, pipeline, image);
    if (!material)
    {
        Msg("[DEBUG-r5-material-publish] acquire failed shader='%s' texture='%s' "
            "lightmap='%s' recipe=%u material=%llu:%u:%u texture_handle=%llu:%u:%u "
            "lightmap_handle=%llu:%u:%u pipeline=%llu:%u:%u image=%ux%u mips=%u "
            "layers=%u format=%u cube=%u srgb=%u new_texture=%u new_lightmap=%u",
            canonical_shader.c_str(), canonical_texture.c_str(), canonical_lightmap.c_str(),
            static_cast<unsigned>(recipe), static_cast<unsigned long long>(handle.owner),
            handle.slot, handle.generation,
            static_cast<unsigned long long>(texture_handle.owner), texture_handle.slot,
            texture_handle.generation, static_cast<unsigned long long>(lightmap_handle.owner),
            lightmap_handle.slot, lightmap_handle.generation,
            static_cast<unsigned long long>(pipeline.owner), pipeline.slot, pipeline.generation,
            image.width, image.height,
            image.mip_levels, image.array_layers, static_cast<unsigned>(image.format),
            image.cube ? 1u : 0u, image.srgb ? 1u : 0u,
            new_texture ? 1u : 0u, new_lightmap ? 1u : 0u);
        FlushLog();
        const bool material_destroyed = m_impl->device.destroy_sampled_opaque_material(handle);
        const bool textures_destroyed = material_destroyed && rollback_unpublished_textures();
        Msg("[DEBUG-r5-material-publish] rollback material_destroyed=%u "
            "textures_destroyed=%u",
            material_destroyed ? 1u : 0u, textures_destroyed ? 1u : 0u);
        FlushLog();
        R_ASSERT2(material_destroyed && textures_destroyed, "R5 world material rollback failed");
        return {};
    }

    Impl::MaterialEntry* material_entry = m_impl->material_entry(material.get());
    if (!material_entry || material_entry->texture_index >= m_impl->world_textures.size())
    {
        release_sampled_opaque_material(material);
        rollback_surface_textures();
        return {};
    }
    try
    {
        for (PendingSurfaceTexture& pending : pending_surface_textures)
        {
            if (!valid_handle_value(pending.handle))
                continue;
            std::size_t index = m_impl->world_textures.size();
            for (std::size_t candidate = 0; candidate < m_impl->world_textures.size(); ++candidate)
            {
                if (m_impl->world_textures[candidate].handle == pending.handle)
                {
                    index = candidate;
                    break;
                }
            }
            if (index == m_impl->world_textures.size())
            {
                m_impl->world_textures.push_back({
                    std::move(pending.canonical_name),
                    pending.handle,
                    pending.image,
                    pending.source_generation,
                    0,
                });
                pending.owns_handle = false;
            }
            material_entry->auxiliary_texture_indices[material_entry->auxiliary_texture_count++] =
                index;
            ++m_impl->world_textures[index].material_count;
        }
        material_entry->shader_identity = canonical_shader;
        material_entry->ordered_flags = ordered_flags;
        material_entry->forward_only =
            (ordered_flags == 0 &&
                r4_forward_only_placeholder(canonical_shader, canonical_texture)) ||
            (recipe_data && xray::render::r5::r5_forward_only_shader(
                canonical_shader, recipe_data->priority));
        const bool unknown = !recipe_data && material_entry->ordered_flags == 0;
        if ((material_entry->forward_only || unknown) &&
            m_impl->reported_materials.insert(canonical_shader).second)
        {
            Msg("! R5 %s shader '%s' (texture '%s')", material_entry->forward_only ?
                    "does not draw, for lack of its forward pass," : "draws as opaque the unknown",
                canonical_shader.c_str(), canonical_texture.c_str());
        }
        material_entry->texture_identity = canonical_texture;
        material_entry->lightmap_identity = canonical_lightmap;
        m_impl->world_textures[material_entry->texture_index].canonical_name = canonical_texture;
        m_impl->world_textures[material_entry->texture_index].source_generation = source_generation;
        if (valid_handle_value(lightmap_handle))
        {
            if (material_entry->lightmap_texture_index >= m_impl->world_textures.size())
                throw std::runtime_error("R5 lightmap texture publication failed");
            m_impl->world_textures[material_entry->lightmap_texture_index].canonical_name =
                canonical_lightmap;
            m_impl->world_textures[material_entry->lightmap_texture_index].source_generation =
                lightmap_source_generation;
        }
    }
    catch (...)
    {
        release_sampled_opaque_material(material);
        rollback_surface_textures();
        return {};
    }
    return material;
}

void R5RenderInterface::report_material_fallback_once(LPCSTR shader, LPCSTR texture) noexcept
{
    const std::pair<std::string, std::string> identity = {shader ? shader : "",
        texture ? texture : ""};
    if (std::find(m_impl->material_fallbacks.begin(), m_impl->material_fallbacks.end(), identity) !=
        m_impl->material_fallbacks.end())
    {
        return;
    }
    try
    {
        m_impl->material_fallbacks.push_back(identity);
    }
    catch (...)
    {
        return;
    }
    Msg("! R5 uses identity-color fallback for world material '%s' / '%s'", shader ? shader : "",
        texture ? texture : "");
}

bool R5RenderInterface::replace_visual_material(R5RenderVisual& visual, LPCSTR shader,
    LPCSTR texture) noexcept
{
    if (!visual.belongs_to(*this, m_impl->owner_token) || !m_impl->owns_visual_address(&visual))
    {
        return false;
    }
    const auto& current = visual.geometry_;
    if (!current)
        return true;
    if (current->draw_kind() != WorldDrawKind::SampledOpaque)
        return false;

    auto material = acquire_world_material(shader, texture);
    if (!material)
        return false;
    if (current->material().get() == material.get())
        return true;

    auto replacement = create_sampled_opaque_geometry_record(current->mesh(), std::move(material),
        current->slice(), current->bounds());
    Impl::GeometryEntry* old_entry = m_impl->geometry_entry(current.get());
    Impl::GeometryEntry* new_entry =
        replacement ? m_impl->geometry_entry(replacement.get()) : nullptr;
    if (!old_entry || !new_entry || old_entry == new_entry || old_entry->visual_count == 0 ||
        new_entry->pending_release)
    {
        return false;
    }

    ++new_entry->visual_count;
    visual.geometry_ = std::move(replacement);
    --old_entry->visual_count;
    if (old_entry->visual_count == 0)
    {
        old_entry->pending_release = true;
        if (!m_impl->request_mesh_release_if_unused(old_entry->mesh_index))
            return false;
    }
    const bool collected = m_impl->collect_released_resources();
    R_ASSERT2(collected, "R5 material override resource collection failed");
    return collected;
}

IRender_ObjectSpecific* R5RenderInterface::ros_create(IRenderable*)
{
    return r5_create_object_specific();
}

void R5RenderInterface::ros_destroy(IRender_ObjectSpecific*& object)
{
    xr_delete(object);
}

IRender_Light* R5RenderInterface::light_create()
{
    R5Light* light = xr_new<R5Light>();
    try
    {
        m_impl->light_adapters.insert(light);
    }
    catch (...)
    {
        xr_delete(light);
        return nullptr;
    }
    return light;
}

void R5RenderInterface::light_destroy(IRender_Light* light)
{
    const auto found = std::find_if(m_impl->light_adapters.begin(), m_impl->light_adapters.end(),
        [light](R5Light* candidate)
        { return static_cast<IRender_Light*>(candidate) == light; });
    if (found != m_impl->light_adapters.end())
    {
        m_impl->indirect_light_cache.erase(*found);
        m_impl->light_adapters.erase(found);
    }
}

IRender_Glow* R5RenderInterface::glow_create()
{
    return xr_new<R5Glow>();
}

IRenderVisual* R5RenderInterface::model_CreateParticles(LPCSTR name)
{
    if (!name || !*name)
        return nullptr;
    ParticleEffectDefinition* definition = m_impl->particle_library.find_effect(name);
    if (!definition)
    {
        ParticleGroupDefinition* group = m_impl->particle_library.find_group(name);
        if (!group)
            return nullptr;
        R5RenderVisual* hierarchy = create_hierarchy_visual(
            MT_PARTICLE_EFFECT,
            {{0.f, 0.f, 0.f}, 0.5f, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}});
        if (!hierarchy)
            return nullptr;
        hierarchy->particle_name_ = group->name;
        hierarchy->particle_group_time_limit_ = group->time_limit;
        hierarchy->owns_children_ = true;
        for (const ParticleGroupEffect& source : group->effects)
        {
            if (!source.flags.test(ParticleGroupEffect::Enabled))
                continue;
            ParticleEffectDefinition* child_definition =
                m_impl->particle_library.find_effect(source.effect_name.c_str());
            R5RenderVisual* child = child_definition ? create_hierarchy_visual(
                MT_PARTICLE_EFFECT,
                {{0.f, 0.f, 0.f}, 0.5f, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}}) : nullptr;
            if (!child || !child->compile_particle_effect(child_definition))
            {
                if (child)
                    destroy_visual(child);
                destroy_visual(hierarchy);
                return nullptr;
            }
            hierarchy->children_.push_back(child);
        }
        if (hierarchy->children_.empty())
        {
            destroy_visual(hierarchy);
            return nullptr;
        }
        return hierarchy;
    }
    R5RenderVisual* visual = create_hierarchy_visual(
        MT_PARTICLE_EFFECT, {{0.f, 0.f, 0.f}, 0.5f, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}});
    if (!visual || !visual->compile_particle_effect(definition))
    {
        if (visual)
            destroy_visual(visual);
        return nullptr;
    }
    return visual;
}

R5RenderVisual* R5RenderInterface::load_visual(LPCSTR name, IReader& reader,
    bool level_visual) noexcept
{
    ogf_header header = {};
    IReader* header_chunk = reader.open_chunk(OGF_HEADER);
    if (!header_chunk || header_chunk->length() != sizeof(header))
    {
        if (header_chunk)
            header_chunk->close();
        return nullptr;
    }
    header_chunk->r(&header, sizeof(header));
    header_chunk->close();
    if (header.format_version != xrOGF_FormatVersion ||
        !valid(validate_geometry_bounds(ogf_bounds(header))))
    {
        return nullptr;
    }

    Fmatrix tree_transform;
    tree_transform.identity();
    std::array<float, 5> tree_color_scale = {};
    std::array<float, 5> tree_color_bias = {};
    const bool tree_visual = header.type == MT_TREE_ST || header.type == MT_TREE_PM;
    if (tree_visual)
    {
        IReader* tree = reader.open_chunk(OGF_TREEDEF2);
        const std::size_t tree_definition_size = sizeof(Fmatrix) +
                                                 tree_color_scale.size() * sizeof(float) +
                                                 tree_color_bias.size() * sizeof(float);
        if (!tree || tree->elapsed() < static_cast<int>(tree_definition_size))
        {
            if (tree)
                tree->close();
            return nullptr;
        }
        tree->r(&tree_transform, sizeof(tree_transform));
        tree->r(tree_color_scale.data(), static_cast<int>(tree_color_scale.size() * sizeof(float)));
        tree->r(tree_color_bias.data(), static_cast<int>(tree_color_bias.size() * sizeof(float)));
        tree->close();
        for (std::size_t index = 0; index < tree_color_scale.size(); ++index)
        {
            tree_color_scale[index] *= 0.5f;
            tree_color_bias[index] *= 0.5f;
        }
    }

    shared_str shader_identity;
    shared_str texture_identity;
    if (IReader* texture = reader.open_chunk(OGF_TEXTURE))
    {
        texture->r_stringZ(texture_identity);
        texture->r_stringZ(shader_identity);
        texture->close();
    }
    else if (level_visual && header.shader_id < m_impl->level_materials.size())
    {
        shader_identity = m_impl->level_materials[header.shader_id].first;
        texture_identity = m_impl->level_materials[header.shader_id].second;
    }

    if (is_skeletal_visual_type(header.type))
    {
        R5SkeletalVisual* visual = nullptr;
        std::unique_ptr<R5SkeletalVisual> skeletal = R5SkeletalVisual::Load(
            *this, m_impl->owner_token, name, reader, header.type, ogf_bounds(header));
        if (!skeletal || !skeletal->belongs_to(*this, m_impl->owner_token))
            return nullptr;
        skeletal->shader_identity_ = shader_identity;
        skeletal->texture_identity_ = texture_identity;
        skeletal->default_shader_identity_ = shader_identity;
        skeletal->default_texture_identity_ = texture_identity;
        const std::size_t visual_slot = m_impl->acquire_visual_slot();
        visual = skeletal.get();
        if (!m_impl->publish_visual(visual_slot, std::move(skeletal)))
        {
            if (visual_slot < m_impl->visuals.size())
                m_impl->release_visual_slot(visual_slot);
            return nullptr;
        }
        if (!visual)
            return nullptr;

        if (IReader* linked = reader.open_chunk(OGF_CHILDREN_L))
        {
            bool valid_children = linked->elapsed() >= static_cast<int>(sizeof(u32));
            const u32 count = valid_children ? linked->r_u32() : 0;
            valid_children = valid_children && count != 0 &&
                             count <= static_cast<u32>(linked->elapsed() / sizeof(u32));
            try
            {
                if (valid_children)
                {
                    visual->linked_child_ids_.resize(count);
                    linked->r(visual->linked_child_ids_.data(), count * sizeof(u32));
                }
            }
            catch (...)
            {
                valid_children = false;
            }
            linked->close();
            if (!valid_children)
            {
                R5RenderVisual* rollback = visual;
                destroy_visual(rollback);
                return nullptr;
            }
            visual->owns_children_ = false;
            return visual;
        }

        // R5SkeletalVisual retains embedded skeletal child geometry as shared
        // surface records. Creating a second visual tree for the same chunks
        // only duplicates ownership; collection already submits these records.
        if (!visual->source_geometry().empty())
            return visual;

        IReader* children = reader.open_chunk(OGF_CHILDREN);
        if (!children)
            return visual;
        visual->owns_children_ = true;
        bool valid_children = true;
        for (u32 index = 0; valid_children; ++index)
        {
            IReader* child_reader = children->open_chunk(index);
            if (!child_reader)
                break;
            string_path child_name;
            xr_sprintf(child_name, "%s:%u", name ? name : "<skeletal>", index + 1);
            R5RenderVisual* child = load_visual(child_name, *child_reader, false);
            child_reader->close();
            if (!child)
            {
                valid_children = false;
                break;
            }
            try
            {
                visual->children_.push_back(child);
            }
            catch (...)
            {
                R5RenderVisual* orphan = child;
                destroy_visual(orphan);
                valid_children = false;
            }
        }
        children->close();
        if (!valid_children || visual->children_.empty())
        {
            R5RenderVisual* rollback = visual;
            destroy_visual(rollback);
            return nullptr;
        }
        return visual;
    }

    if (header.type == MT_LOD)
    {
        IReader* lod = reader.open_chunk(OGF_LODDEF2);
        constexpr std::size_t lod_definition_size = 8 * 4 * sizeof(R5LodVertex);
        static_assert(sizeof(R5LodVertex) == 28,
            "R5 must read the exact R4 FLOD::_vertex archive ABI");
        if (!lod || lod->length() != static_cast<int>(lod_definition_size))
        {
            if (lod)
                lod->close();
            return nullptr;
        }
        R5RenderVisual* visual = create_hierarchy_visual(header.type, ogf_bounds(header));
        if (!visual)
        {
            lod->close();
            return nullptr;
        }
        bool valid_lod = true;
        for (R5LodFacet& facet : visual->lod_facets_)
        {
            lod->r(facet.vertices.data(), static_cast<int>(sizeof(facet.vertices)));
            Fvector normal;
            Fvector triangle;
            normal.set(0.f, 0.f, 0.f);
            triangle.mknormal(facet.vertices[0].position, facet.vertices[1].position,
                facet.vertices[2].position);
            normal.add(triangle);
            triangle.mknormal(facet.vertices[1].position, facet.vertices[2].position,
                facet.vertices[3].position);
            normal.add(triangle);
            triangle.mknormal(facet.vertices[2].position, facet.vertices[3].position,
                facet.vertices[0].position);
            normal.add(triangle);
            triangle.mknormal(facet.vertices[3].position, facet.vertices[0].position,
                facet.vertices[1].position);
            normal.add(triangle);
            normal.div(4.f);
            valid_lod = valid_lod && normal.square_magnitude() > EPS_S;
            if (valid_lod)
            {
                facet.normal.normalize(normal);
                facet.normal.invert();
            }
        }
        lod->close();

        Fvector radius;
        visual->visibility_.box.getradius(radius);
        std::array<float, 3> sorted_radius = {radius.x, radius.y, radius.z};
        std::sort(sorted_radius.begin(), sorted_radius.end());
        const float sphere_radius = visual->visibility_.sphere.R;
        const float middle_radius = sorted_radius[1];
        const float ratio =
            sphere_radius > EPS_S ? std::clamp(middle_radius / sphere_radius, -1.f, 1.f) : 0.f;
        const float radicand =
            std::max(0.f, sphere_radius * sphere_radius - middle_radius * middle_radius);
        const float projected_area = 2.f * (sphere_radius * sphere_radius * std::asin(ratio) +
                                               middle_radius * std::sqrt(radicand));
        const float sphere_area = PI * sphere_radius * sphere_radius;
        visual->lod_factor_ = sphere_area > EPS_S ? projected_area / sphere_area : 0.f;
        valid_lod = valid_lod && std::isfinite(visual->lod_factor_) && visual->lod_factor_ > 0.f;

        std::string lod_textures = texture_identity.c_str();
        lod_textures += ",";
        lod_textures += texture_identity.c_str();
        lod_textures += "_nm";
        visual->lod_material_ =
            acquire_world_material(shader_identity.c_str(), lod_textures.c_str(), true);
        valid_lod = valid_lod && static_cast<bool>(visual->lod_material_);
        if (!valid_lod)
        {
            R5RenderVisual* rollback = visual;
            destroy_visual(rollback);
            return nullptr;
        }
        visual->shader_identity_ = shader_identity;
        visual->texture_identity_ = texture_identity;
        visual->default_shader_identity_ = shader_identity;
        visual->default_texture_identity_ = texture_identity;

        if (IReader* linked = reader.open_chunk(OGF_CHILDREN_L))
        {
            bool valid_children = linked->elapsed() >= static_cast<int>(sizeof(u32));
            const u32 count = valid_children ? linked->r_u32() : 0;
            valid_children = valid_children && count != 0 &&
                             count <= static_cast<u32>(linked->elapsed() / sizeof(u32));
            try
            {
                if (valid_children)
                {
                    visual->linked_child_ids_.resize(count);
                    linked->r(visual->linked_child_ids_.data(), count * sizeof(u32));
                }
            }
            catch (...)
            {
                valid_children = false;
            }
            linked->close();
            if (!valid_children)
            {
                R5RenderVisual* rollback = visual;
                destroy_visual(rollback);
                return nullptr;
            }
            visual->owns_children_ = false;
            return visual;
        }

        IReader* children = reader.open_chunk(OGF_CHILDREN);
        if (!children)
        {
            R5RenderVisual* rollback = visual;
            destroy_visual(rollback);
            return nullptr;
        }
        visual->owns_children_ = true;
        for (u32 index = 0;; ++index)
        {
            IReader* child_reader = children->open_chunk(index);
            if (!child_reader)
                break;
            string_path child_name;
            xr_sprintf(child_name, "%s:%u", name ? name : "<lod>", index + 1);
            R5RenderVisual* child = load_visual(child_name, *child_reader, false);
            child_reader->close();
            if (!child)
            {
                children->close();
                R5RenderVisual* rollback = visual;
                destroy_visual(rollback);
                return nullptr;
            }
            try
            {
                visual->children_.push_back(child);
            }
            catch (...)
            {
                R5RenderVisual* orphan = child;
                destroy_visual(orphan);
                children->close();
                R5RenderVisual* rollback = visual;
                destroy_visual(rollback);
                return nullptr;
            }
        }
        children->close();
        if (visual->children_.empty())
        {
            R5RenderVisual* rollback = visual;
            destroy_visual(rollback);
            return nullptr;
        }
        return visual;
    }

    if (header.type == MT_HIERRARHY)
    {
        R5RenderVisual* hierarchy = create_hierarchy_visual(header.type, ogf_bounds(header));
        if (!hierarchy)
            return nullptr;
        hierarchy->shader_identity_ = shader_identity;
        hierarchy->texture_identity_ = texture_identity;
        hierarchy->default_shader_identity_ = shader_identity;
        hierarchy->default_texture_identity_ = texture_identity;

        if (IReader* linked = reader.open_chunk(OGF_CHILDREN_L))
        {
            if (linked->elapsed() < static_cast<int>(sizeof(u32)))
            {
                linked->close();
                R5RenderVisual* rollback = hierarchy;
                destroy_visual(rollback);
                return nullptr;
            }
            const u32 count = linked->r_u32();
            if (count > static_cast<u32>(linked->elapsed() / sizeof(u32)))
            {
                linked->close();
                R5RenderVisual* rollback = hierarchy;
                destroy_visual(rollback);
                return nullptr;
            }
            try
            {
                hierarchy->linked_child_ids_.resize(count);
                linked->r(hierarchy->linked_child_ids_.data(), count * sizeof(u32));
            }
            catch (...)
            {
                linked->close();
                R5RenderVisual* rollback = hierarchy;
                destroy_visual(rollback);
                return nullptr;
            }
            linked->close();
            hierarchy->owns_children_ = false;
            return hierarchy;
        }

        IReader* children = reader.open_chunk(OGF_CHILDREN);
        if (!children)
        {
            R5RenderVisual* rollback = hierarchy;
            destroy_visual(rollback);
            return nullptr;
        }
        hierarchy->owns_children_ = true;
        for (u32 index = 0;; ++index)
        {
            IReader* child_reader = children->open_chunk(index);
            if (!child_reader)
                break;
            string_path child_name;
            xr_sprintf(child_name, "%s:%u", name ? name : "<embedded>", index + 1);
            R5RenderVisual* child = load_visual(child_name, *child_reader, false);
            child_reader->close();
            if (!child)
            {
                children->close();
                R5RenderVisual* rollback = hierarchy;
                destroy_visual(rollback);
                return nullptr;
            }
            try
            {
                hierarchy->children_.push_back(child);
            }
            catch (...)
            {
                R5RenderVisual* owned_child = child;
                destroy_visual(owned_child);
                children->close();
                R5RenderVisual* rollback = hierarchy;
                destroy_visual(rollback);
                return nullptr;
            }
        }
        children->close();
        if (hierarchy->children_.empty())
        {
            R5RenderVisual* rollback = hierarchy;
            destroy_visual(rollback);
            return nullptr;
        }
        return hierarchy;
    }

    if (header.type != MT_NORMAL && header.type != MT_PROGRESSIVE && header.type != MT_TREE_ST &&
        header.type != MT_TREE_PM)
    {
        return nullptr;
    }

    auto material = acquire_world_material(*shader_identity, *texture_identity);
    const bool sampled = static_cast<bool>(material);
    const u32 fallback_color = identity_color(*shader_identity, *texture_identity);
    const u32 level_mesh_fallback_color = fallback_color;
    if (!sampled)
        report_material_fallback_once(*shader_identity, *texture_identity);

    std::vector<VertexPositionColor> color_vertices;
    std::vector<VertexPositionTexcoord> sampled_vertices;
    std::vector<std::uint16_t> embedded_indices;
    MeshHandle mesh;
    MeshHandle deferred_mesh;
    GeometrySlice deferred_slice = {};
    bool new_mesh = false;
    GeometrySlice slice = {};
    const auto rollback_new_mesh = [&]() noexcept
    {
        if (!new_mesh || !valid_handle_value(mesh))
            return true;
        for (Impl::LevelMeshCacheEntry& cached : m_impl->level_mesh_cache)
        {
            if (cached.mesh == mesh)
                cached.mesh = {};
        }
        return destroy_static_mesh(mesh);
    };

    if (IReader* container = reader.open_chunk(OGF_GCONTAINER))
    {
        if (container->length() != static_cast<int>(6 * sizeof(u32)))
        {
            container->close();
            return nullptr;
        }
        const u32 vertex_buffer = container->r_u32();
        slice.first_vertex = container->r_u32();
        slice.vertex_count = container->r_u32();
        const u32 index_buffer = container->r_u32();
        slice.first_index = container->r_u32();
        slice.index_count = container->r_u32();
        container->close();
        if (vertex_buffer >= m_impl->level_vertex_buffers.size() ||
            index_buffer >= m_impl->level_index_buffers.size())
        {
            return nullptr;
        }

        const Impl::LevelVertexBuffer& source = m_impl->level_vertex_buffers[vertex_buffer];
        const Impl::LevelIndexBuffer& indices = m_impl->level_index_buffers[index_buffer];
        const u32 upload_first_vertex = slice.first_vertex;
        const u32 upload_vertex_count = slice.vertex_count;
        const u32 upload_first_index = slice.first_index;
        const u32 upload_index_count = slice.index_count;
        if (upload_first_vertex > source.vertex_count ||
            upload_vertex_count > source.vertex_count - upload_first_vertex ||
            upload_first_index > indices.indices.size() ||
            upload_index_count > indices.indices.size() - upload_first_index)
        {
            return nullptr;
        }
        if (tree_visual)
        {
            const auto recipe_entry = m_impl->r4_material_recipes.find(shader_identity.c_str());
            const bool tree_recipe =
                recipe_entry != m_impl->r4_material_recipes.end() &&
                (recipe_entry->second.recipe == R4MaterialRecipe::TreeWind ||
                    recipe_entry->second.recipe == R4MaterialRecipe::TreeStatic ||
                    recipe_entry->second.recipe == R4MaterialRecipe::TreeWindBlend ||
                    recipe_entry->second.recipe == R4MaterialRecipe::TreeStaticBlend);
            if (!level_visual || !material || !tree_recipe || !declaration_tree(source.declaration))
            {
                Msg("! R5 tree load rejected: name='%s' level=%u material=%u recipe=%u "
                    "declaration=%u",
                    name ? name : "<tree>", level_visual ? 1u : 0u, material ? 1u : 0u,
                    tree_recipe ? 1u : 0u, declaration_tree(source.declaration) ? 1u : 0u);
                return nullptr;
            }

            MeshHandle tree_mesh;
            for (const Impl::LevelTreeMesh& cached : m_impl->level_tree_meshes)
            {
                if (cached.vertex_buffer == vertex_buffer && cached.index_buffer == index_buffer)
                {
                    tree_mesh = cached.mesh;
                    break;
                }
            }
            bool new_tree_mesh = false;
            if (!valid_handle_value(tree_mesh))
            {
                const StaticMeshData tree_data = {
                    vertex_tree_layout(),
                    {source.bytes.data(), source.bytes.size()},
                    source.vertex_count,
                    xray::render::r5::IndexFormat::Uint16,
                    {reinterpret_cast<const std::byte*>(indices.indices.data()),
                        indices.indices.size() * sizeof(std::uint16_t)},
                    indices.indices.size(),
                };
                tree_mesh = create_static_mesh(tree_data);
                if (!valid_handle_value(tree_mesh))
                    return nullptr;
                new_tree_mesh = true;
                try
                {
                    m_impl->level_tree_meshes.push_back({vertex_buffer, index_buffer, tree_mesh});
                }
                catch (...)
                {
                    destroy_static_mesh(tree_mesh);
                    return nullptr;
                }
            }

            R5RenderVisual* visual = create_tree_visual(header.type, ogf_bounds(header));
            if (!visual)
            {
                if (new_tree_mesh)
                {
                    m_impl->level_tree_meshes.pop_back();
                    destroy_static_mesh(tree_mesh);
                }
                return nullptr;
            }
            visual->tree_mesh_ = tree_mesh;
            visual->tree_slice_ = slice;
            visual->tree_material_ = material;
            visual->tree_transform_ = tree_transform;
            std::copy(tree_color_scale.begin(), tree_color_scale.end(), visual->tree_color_scale_);
            std::copy(tree_color_bias.begin(), tree_color_bias.end(), visual->tree_color_bias_);
            visual->tree_static_ =
                recipe_entry->second.recipe == R4MaterialRecipe::TreeStatic ||
                recipe_entry->second.recipe == R4MaterialRecipe::TreeStaticBlend;
            visual->shader_identity_ = shader_identity;
            visual->texture_identity_ = texture_identity;
            visual->default_shader_identity_ = shader_identity;
            visual->default_texture_identity_ = texture_identity;

            bool valid_tree = true;
            if (header.type == MT_TREE_PM)
            {
                IReader* swi = reader.open_chunk(OGF_SWICONTAINER);
                valid_tree = swi && swi->length() == sizeof(u32);
                const u32 swi_id = valid_tree ? swi->r_u32() : 0;
                if (swi)
                    swi->close();
                valid_tree = valid_tree && swi_id < m_impl->level_slide_windows.size();
                if (valid_tree)
                {
                    const auto& windows = m_impl->level_slide_windows[swi_id].windows;
                    try
                    {
                        visual->tree_lods_.reserve(windows.size());
                        for (const FSlideWindow& window : windows)
                        {
                            const u32 window_index_count = static_cast<u32>(window.num_tris) * 3u;
                            if (window.offset > slice.index_count ||
                                window_index_count > slice.index_count - window.offset ||
                                window.num_verts > slice.vertex_count)
                            {
                                valid_tree = false;
                                break;
                            }
                            visual->tree_lods_.push_back({
                                slice.first_vertex,
                                window.num_verts,
                                slice.first_index + window.offset,
                                window_index_count,
                            });
                        }
                    }
                    catch (...)
                    {
                        valid_tree = false;
                    }
                    valid_tree = valid_tree && !visual->tree_lods_.empty();
                }
            }
            valid_tree = valid_tree && m_impl->device.validate_geometry_slice(tree_mesh, slice);
            if (valid_tree && header.type == MT_TREE_PM)
            {
                valid_tree = std::all_of(
                    visual->tree_lods_.begin(), visual->tree_lods_.end(),
                    [this, tree_mesh](const GeometrySlice& lod_slice)
                    { return m_impl->device.validate_geometry_slice(tree_mesh, lod_slice); });
            }
            if (!valid_tree || !visual->belongs_to(*this, m_impl->owner_token))
            {
                R5RenderVisual* rollback = visual;
                destroy_visual(rollback);
                if (new_tree_mesh)
                {
                    m_impl->level_tree_meshes.pop_back();
                    destroy_static_mesh(tree_mesh);
                }
                return nullptr;
            }
            return visual;
        }
        if (sampled && valid_handle_value(m_impl->level_sampled_mesh))
        {
            mesh = m_impl->level_sampled_mesh;
            slice.first_vertex += source.shared_first_vertex;
            slice.first_index += indices.shared_first_index;
            // Water without its vertex light has no usable mesh; Render() skips it.
            const bool usable = material && (source.vertex_color ||
                !xray::render::r5::r5_is_water(
                    m_impl->materials[material->registry_index()].ordered_flags));
            if (source.deferred_static_compatible && usable &&
                valid_handle_value(m_impl->level_deferred_static_lmh_mesh) &&
                source.deferred_first_vertex != std::numeric_limits<u32>::max())
            {
                deferred_mesh = m_impl->level_deferred_static_lmh_mesh;
                deferred_slice = {
                    source.deferred_first_vertex + upload_first_vertex, upload_vertex_count,
                    indices.shared_first_index + upload_first_index, upload_index_count};
            }
        }
        else
        {
            for (const Impl::LevelMeshCacheEntry& cached : m_impl->level_mesh_cache)
            {
                if (cached.vertex_buffer == vertex_buffer && cached.index_buffer == index_buffer &&
                    cached.first_vertex == slice.first_vertex &&
                    cached.vertex_count == slice.vertex_count &&
                    cached.first_index == slice.first_index &&
                    cached.index_count == slice.index_count && cached.tree_visual == tree_visual &&
                    !cached.sampled && cached.fallback_color == level_mesh_fallback_color &&
                    (!tree_visual ||
                        std::memcmp(&cached.tree_transform, &tree_transform, sizeof(Fmatrix)) == 0))
                {
                    mesh = cached.mesh;
                    break;
                }
            }
            if (!valid_handle_value(mesh))
            {
                try
                {
                    color_vertices.resize(upload_vertex_count);
                    for (u32 index = 0; index < upload_vertex_count; ++index)
                    {
                        const u32 source_index = upload_first_vertex + index;
                        const std::byte* vertex =
                            source.bytes.data() +
                            static_cast<std::size_t>(source_index) * source.stride;
                        Fvector position;
                        std::memcpy(&position, vertex + source.position_offset, 3 * sizeof(float));
                        std::memcpy(color_vertices[index].position, &position, 3 * sizeof(float));
                        color_vertices[index].color = level_mesh_fallback_color;
                    }
                }
                catch (...)
                {
                    return nullptr;
                }
                const std::uint16_t* upload_indices = indices.indices.data() + upload_first_index;
                const StaticMeshData mesh_data = xray::render::r5::make_static_mesh_data(
                    color_vertices.data(), color_vertices.size(), upload_indices,
                    upload_index_count);
                mesh = create_static_mesh(mesh_data);
                if (!valid_handle_value(mesh))
                    return nullptr;
                new_mesh = true;
                try
                {
                    m_impl->level_mesh_cache.push_back(
                        {vertex_buffer, index_buffer, slice.first_vertex, slice.vertex_count,
                            slice.first_index, slice.index_count, tree_transform, tree_visual, false,
                            level_mesh_fallback_color, mesh});
                }
                catch (...)
                {
                    destroy_static_mesh(mesh);
                    return nullptr;
                }
            }
            slice.first_vertex = 0;
            slice.first_index = 0;
        }
    }
    else
    {
        IReader* vertices = reader.open_chunk(OGF_VERTICES);
        IReader* indices = reader.open_chunk(OGF_INDICES);
        if (!vertices || !indices || vertices->elapsed() < static_cast<int>(2 * sizeof(u32)) ||
            indices->elapsed() < static_cast<int>(sizeof(u32)))
        {
            if (vertices)
                vertices->close();
            if (indices)
                indices->close();
            return nullptr;
        }
        const u32 fvf = vertices->r_u32();
        const u32 vertex_count = vertices->r_u32();
        u32 stride = 0;
        u32 texcoord_offset = 0;
        if (!fvf_stride(fvf, stride, texcoord_offset) || vertex_count == 0 ||
            vertex_count > static_cast<u32>(vertices->elapsed() / stride))
        {
            vertices->close();
            indices->close();
            return nullptr;
        }
        const u32 index_count = indices->r_u32();
        if (index_count == 0 ||
            index_count > static_cast<u32>(indices->elapsed() / sizeof(std::uint16_t)))
        {
            vertices->close();
            indices->close();
            return nullptr;
        }
        try
        {
            if (sampled)
                sampled_vertices.resize(vertex_count);
            else
                color_vertices.resize(vertex_count);
            embedded_indices.resize(index_count);
            const std::byte* source = static_cast<const std::byte*>(vertices->pointer());
            for (u32 index = 0; index < vertex_count; ++index)
            {
                const std::byte* vertex = source + static_cast<std::size_t>(index) * stride;
                Fvector position;
                std::memcpy(&position, vertex, 3 * sizeof(float));
                if (tree_visual)
                    tree_transform.transform_tiny(position);
                if (sampled)
                {
                    std::memcpy(sampled_vertices[index].position, &position, 3 * sizeof(float));
                    std::memcpy(sampled_vertices[index].texcoord, vertex + texcoord_offset,
                        2 * sizeof(float));
                }
                else
                {
                    std::memcpy(color_vertices[index].position, &position, 3 * sizeof(float));
                    color_vertices[index].color = fallback_color;
                }
            }
            indices->r(embedded_indices.data(), index_count * sizeof(std::uint16_t));
        }
        catch (...)
        {
            vertices->close();
            indices->close();
            return nullptr;
        }
        vertices->close();
        indices->close();
        slice = {0, vertex_count, 0, index_count};
        const StaticMeshData mesh_data =
            sampled ? xray::render::r5::make_static_mesh_data(
                          sampled_vertices.data(), sampled_vertices.size(), embedded_indices.data(),
                          embedded_indices.size())
                    : xray::render::r5::make_static_mesh_data(
                          color_vertices.data(), color_vertices.size(), embedded_indices.data(),
                          embedded_indices.size());
        mesh = create_static_mesh(mesh_data);
        if (!valid_handle_value(mesh))
            return nullptr;
        new_mesh = true;
    }

    if (header.type == MT_PROGRESSIVE || header.type == MT_TREE_PM)
    {
        IReader* swi = reader.open_chunk(OGF_SWIDATA);
        if (!swi || swi->elapsed() < static_cast<int>(5 * sizeof(u32) + sizeof(FSlideWindow)))
        {
            if (swi)
                swi->close();
            rollback_new_mesh();
            return nullptr;
        }
        swi->advance(4 * sizeof(u32));
        const u32 count = swi->r_u32();
        if (count == 0 || count > static_cast<u32>(swi->elapsed() / sizeof(FSlideWindow)))
        {
            swi->close();
            rollback_new_mesh();
            return nullptr;
        }
        FSlideWindow full_lod = {};
        swi->r(&full_lod, sizeof(full_lod));
        swi->close();
        if (full_lod.num_tris == 0 || full_lod.num_verts == 0 ||
            full_lod.offset > std::numeric_limits<u32>::max() - slice.first_index ||
            static_cast<u32>(full_lod.num_tris) > std::numeric_limits<u32>::max() / 3u)
        {
            rollback_new_mesh();
            return nullptr;
        }
        slice.first_index += full_lod.offset;
        slice.index_count = static_cast<u32>(full_lod.num_tris) * 3u;
        slice.vertex_count = full_lod.num_verts;
        if (valid_handle_value(deferred_mesh))
        {
            deferred_slice.first_index += full_lod.offset;
            deferred_slice.index_count = static_cast<u32>(full_lod.num_tris) * 3u;
            deferred_slice.vertex_count = full_lod.num_verts;
        }
    }

    auto geometry =
        sampled ? create_sampled_opaque_geometry_record(mesh, material, slice, ogf_bounds(header))
                : create_geometry_record(mesh, m_impl->device.bootstrap_world_pipeline(), slice,
                      ogf_bounds(header));
    if (!geometry)
    {
        rollback_new_mesh();
        return nullptr;
    }
    R5RenderVisual* visual = create_visual(geometry);
    if (!visual)
    {
        const bool rolled_back = m_impl->rollback_unpublished_geometry(geometry.get());
        R_ASSERT2(rolled_back, "R5 OGF geometry publication rollback failed");
        geometry.reset();
        rollback_new_mesh();
        return nullptr;
    }
    visual->type_ = header.type;
    visual->deferred_static_lmh_mesh_ = deferred_mesh;
    visual->deferred_static_lmh_slice_ = deferred_slice;
    visual->shader_identity_ = shader_identity;
    visual->texture_identity_ = texture_identity;
    visual->default_shader_identity_ = shader_identity;
    visual->default_texture_identity_ = texture_identity;
    return visual;
}

IRenderVisual* R5RenderInterface::model_Create(LPCSTR name, IReader* data)
{
    if (!name || !*name)
        return nullptr;

    ++m_impl->model_create_requests;
    std::string canonical_name;
    if (!canonical_model_name(name, canonical_name))
        return nullptr;
    if (R5RenderVisual* pooled = m_impl->model_pool.reuse(canonical_name))
    {
        pooled->restore_spawn_state();
        return pooled;
    }
    const auto create_instance = [&](const R5RenderVisual& prototype) -> R5RenderVisual*
    {
        R5RenderVisual* instance = duplicate_visual(prototype);
        if (!instance)
            return nullptr;
        instance->remember_spawn_state();
        m_impl->model_pool.enroll(instance, canonical_name);
        return instance;
    };
    for (const auto& prototype : m_impl->model_prototypes)
    {
        if (prototype.first == canonical_name)
        {
            ++m_impl->model_cache_hits;
            if ((m_impl->model_create_requests & 63u) == 0)
            {
                Msg("* R5 model cache: requests=%zu hits=%zu misses=%zu prototypes=%zu "
                    "live=%zu",
                    m_impl->model_create_requests, m_impl->model_cache_hits,
                    m_impl->model_cache_misses, m_impl->model_prototypes.size(),
                    m_impl->live_visual_count);
                FlushLog();
            }
            return prototype.second ? create_instance(*prototype.second) : nullptr;
        }
    }
    ++m_impl->model_cache_misses;

    IReader* reader = data;
    if (!reader)
    {
        string_path path;
        string_path normalized;
        if (strext(name))
            xr_strcpy(normalized, name);
        else
            strconcat(sizeof(normalized), normalized, name, ".ogf");
        if (FS.exist(name))
            xr_strcpy(path, name);
        else if (!FS.exist(path, "$level$", normalized) &&
            !FS.exist(path, "$game_meshes$", normalized))
            return nullptr;
        reader = FS.r_open(path);
        if (!reader)
            return nullptr;
    }
    R5RenderVisual* prototype = load_visual(name, *reader, false);
    if (!data)
        FS.r_close(reader);
    if (!prototype)
        return nullptr;
    try
    {
        m_impl->model_prototypes.emplace_back(canonical_name, prototype);
    }
    catch (...)
    {
        destroy_visual(prototype);
        return nullptr;
    }
    if (g_pGamePersistent)
        g_pGamePersistent->RegisterModel(prototype);
    if (R5RenderVisual* instance = create_instance(*prototype))
        return instance;
    m_impl->model_prototypes.pop_back();
    destroy_visual(prototype);
    return nullptr;
}

IRenderVisual* R5RenderInterface::model_CreateChild(LPCSTR name, IReader* data)
{
    return data ? load_visual(name, *data, false) : model_Create(name, nullptr);
}

IRenderVisual* R5RenderInterface::model_Duplicate(IRenderVisual* visual)
{
    if (!visual)
        return nullptr;

    for (const auto& candidate : m_impl->visuals)
    {
        if (static_cast<IRenderVisual*>(candidate.get()) == visual)
            return duplicate_visual(*candidate);
    }
    return nullptr;
}

void R5RenderInterface::model_Delete(IRenderVisual*& visual, BOOL discard)
{
    // The address alone decides: the pointer may be stale.
    R5RenderVisual* model = static_cast<R5RenderVisual*>(visual);
    visual = nullptr;
    if (!m_impl->owns_visual_address(model))
        return;
    if (g_bRendering)
        m_impl->models_to_retire.push_back(model);
    else
        retire_model(model, discard != FALSE);
}

void R5RenderInterface::retire_model(R5RenderVisual* visual, bool discard)
{
    if (!m_impl->owns_visual_address(visual) ||
        (!discard && m_impl->model_pool.park(visual)))
    {
        return;
    }
    const bool destroyed = destroy_visual(visual);
    R_ASSERT2(destroyed, "R5 model visual destruction failed");
}

void R5RenderInterface::retire_queued_models()
{
    for (R5RenderVisual* visual : std::exchange(m_impl->models_to_retire, {}))
        retire_model(visual, false);
}

void R5RenderInterface::destroy_pooled_models()
{
    retire_queued_models();
    for (R5RenderVisual* visual : m_impl->model_pool.parked_models())
        retire_model(visual, true);
}

void R5RenderInterface::model_Logging(BOOL)
{
}
void R5RenderInterface::models_Prefetch()
{
}
void R5RenderInterface::models_PrefetchOne(LPCSTR, bool)
{
}
void R5RenderInterface::models_Clear(BOOL)
{
    destroy_pooled_models();
    std::vector<R5RenderVisual*> prototypes;
    prototypes.reserve(m_impl->model_prototypes.size());
    for (const auto& entry : m_impl->model_prototypes)
        prototypes.push_back(entry.second);
    m_impl->model_prototypes.clear();
    for (R5RenderVisual*& prototype : prototypes)
    {
        if (prototype && m_impl->owns_visual_address(prototype))
            destroy_visual(prototype);
    }
}

bool R5RenderInterface::models_Exists(LPCSTR name)
{
    std::string canonical_name;
    if (!canonical_model_name(name, canonical_name))
        return false;
    const bool cached = std::any_of(m_impl->model_prototypes.begin(), m_impl->model_prototypes.end(),
        [&canonical_name](const auto& entry)
        { return entry.first == canonical_name; });
    if (cached)
        return true;

    // Match the legacy renderer's existence contract: an uncached model exists
    // when it can be loaded successfully. model_Create retains its prototype in
    // the cache; discard only the temporary instance returned to this probe.
    IRenderVisual* visual = model_Create(name, nullptr);
    if (!visual)
        return false;
    model_Delete(visual, FALSE);
    return true;
}
void R5RenderInterface::TakeScreenshot(LPCSTR, Fvector2, DxEncoding)
{
    unsupported("TakeScreenshot");
}
BOOL R5RenderInterface::occ_visible(vis_data&)
{
    return TRUE;
}
BOOL R5RenderInterface::occ_visible(Fbox&)
{
    return TRUE;
}
BOOL R5RenderInterface::occ_visible(sPoly&)
{
    return TRUE;
}

std::uint32_t R5RenderInterface::light_texture_material(const std::string& name)
{
    // r4_rendertarget.cpp: spots without a texture of their own use this one.
    static const std::string default_name = "lights\\lights_spot01";
    const std::string& key = name.empty() ? default_name : name;
    auto entry = m_impl->light_textures.find(key);
    if (entry == m_impl->light_textures.end())
    {
        entry = m_impl->light_textures.emplace(
            key, acquire_world_material("models\\selflight", key.c_str())).first;
        if (!entry->second)
            Msg("! R5 cannot load the light texture %s", key.c_str());
    }
    if (!entry->second)
    {
        return key == default_name ? xray::render::r5::R5GameplayInvalidIndex :
            light_texture_material(default_name);
    }
    // The fallback of a texture that still streams is white.
    return m_impl->device.sampled_image_ready(entry->second->texture()) ?
        entry->second->handle().slot : xray::render::r5::R5GameplayInvalidIndex;
}

void R5RenderInterface::prepare_local_lights()
{
    using namespace xray::render::r5;
    const float camera[3] = {
        Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z};
    auto& local_lights = m_impl->local_lights;
    local_lights.clear();
    for (const FrameLight& source : m_impl->frame_lights.lights())
    {
        if (source.type == FrameLightType::Direct || source.type == FrameLightType::Reflected)
            continue;
        const float fade = r4_light_fade(source, camera, ps_r2_slight_fade,
            m_impl->tree_lod_start, m_impl->tree_lod_end);
        if (fade <= 0.f)
            continue;
        Impl::LocalLight& local = local_lights.emplace_back();
        local.light = source;
        local.fade = fade;
        if (source.hud)
        {
            // R4 hud_light_apply: from where the HUD projection shows the light
            // to the place that looks the same in the world projection.
            Fvector position = {source.position[0], source.position[1], source.position[2]};
            Fvector direction = {source.direction[0], source.direction[1], source.direction[2]};
            Device.hud_to_world(position);
            Device.hud_to_world_dir(direction);
            std::copy_n(&position.x, 3, local.light.position);
            std::copy_n(&direction.x, 3, local.light.direction);
        }
    }
    // Lights that reach the camera come first, then the nearest ones.
    std::ranges::stable_sort(local_lights, {}, [&camera](const Impl::LocalLight& local) {
        const float* position = local.light.position;
        return std::pair(frame_light_influence_distance_squared(local.light, camera),
            _sqr(position[0] - camera[0]) + _sqr(position[1] - camera[1]) +
                _sqr(position[2] - camera[2]));
    });
    if (local_lights.size() > R5GameplayMaxLights)
    {
        m_impl->report_omission_once("light beyond the limit of the frame");
        local_lights.resize(R5GameplayMaxLights);
    }

    auto& views = m_impl->local_light_views;
    views.clear();
    std::vector<SpotShadowTileRequest> requests;
    const auto request_map = [&](const FrameLight& view) {
        const auto cached = m_impl->spot_shadow_cached_sizes.find(view.identity);
        requests.push_back({view.identity, r4_spot_shadow_size(view, camera,
            {ps_r2_ls_squality, static_cast<std::uint32_t>(ps_ssfx_shadows.x),
                static_cast<std::uint32_t>(ps_ssfx_shadows.y), .25f},
            cached != m_impl->spot_shadow_cached_sizes.end() ? cached->second : 0U)});
    };
    m_impl->shadow_map_cache.begin_frame(m_impl->device.gameplay_frames_drawn());
    for (Impl::LocalLight& local : local_lights)
    {
        FrameLight light = local.light;
        if (light.shadow)
            light.range = m_impl->shadow_map_cache.stable_range(light.identity, light.range);
        local.first_view = static_cast<std::uint32_t>(views.size());
        if (light.type == FrameLightType::Spot)
        {
            local.projected_material = light_texture_material(light.texture);
            FrameLight view = light;
            view.identity *= 8U;
            views.push_back({r4_spot_projection(view), view.identity, {}});
            if (light.shadow && requests.size() < R5GameplayMaxLocalShadows)
                request_map(view);
            else if (light.shadow)
                m_impl->report_omission_once("local shadow beyond the limit of the frame");
        }
        else if (light.shadow)
        {
            // Only faces that light something in view need a map.
            const std::array<FrameLight, 6> faces = r4_point_shadow_faces(light);
            std::array<bool, 6> visible;
            std::ranges::transform(faces, visible.begin(), [this](const FrameLight& face) {
                // Encloses the light of the face, whose corners r4_light_sphere cuts.
                const float radius = face.range * .8660254f;
                Fvector center;
                center.mad(Fvector{face.position[0], face.position[1], face.position[2]},
                    Fvector{face.direction[0], face.direction[1], face.direction[2]}, radius);
                return ViewBase.testSphere_dirty(center, radius) != FALSE;
            });
            const auto needed = static_cast<std::size_t>(std::ranges::count(visible, true));
            if (needed == 0)
                continue;
            if (requests.size() + needed > R5GameplayMaxLocalShadows)
            {
                m_impl->report_omission_once("local shadow beyond the limit of the frame");
                continue;
            }
            for (std::size_t index = 0; index != faces.size(); ++index)
            {
                views.push_back(
                    {r4_spot_projection(faces[index]), faces[index].identity, {}});
                if (visible[index])
                    request_map(faces[index]);
            }
        }
        local.view_count = static_cast<std::uint32_t>(views.size()) - local.first_view;
    }
    m_impl->spot_shadow_cached_sizes.clear();
    for (const SpotShadowTileRequest& request : requests)
        m_impl->spot_shadow_cached_sizes.emplace(request.light_identity, request.size);
    std::vector<SpotShadowTile>& tiles = m_impl->shadow_tiles;
    if (!fit_r5_spot_shadow_tiles(requests, tiles))
        m_impl->report_omission_once("local shadows that do not fit their atlas");
    for (const SpotShadowTile& tile : tiles)
    {
        std::ranges::find(views, tile.light_identity, &Impl::LocalLightView::identity)->tile =
            tile;
    }
}

void R5RenderInterface::Calculate()
{
    using CalculateClock = std::chrono::steady_clock;
    const auto calculate_begin = CalculateClock::now();
    m_impl->publish_prepared_dds();
    auto calculate_phase = calculate_begin;
    const auto finish_phase = [&calculate_phase]()
    {
        const auto now = CalculateClock::now();
        const double elapsed =
            std::chrono::duration<double, std::milli>(now - calculate_phase).count();
        calculate_phase = now;
        return elapsed;
    };
    double setup_ms = 0.0;
    double portal_ms = 0.0;
    double static_ms = 0.0;
    double dynamic_ms = 0.0;
    double details_ms = 0.0;
    double hud_ms = 0.0;
    double casters_ms = 0.0;
    double seal_ms = 0.0;
    std::size_t static_submission_count = 0;
    std::size_t dynamic_candidate_count = 0;
    std::size_t caster_object_count = 0;
    std::size_t detail_submission_count = 0;

    ViewBase.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    if (m_impl->calculate_active)
    {
        fail_world_collection();
        return;
    }
    m_impl->calculate_active = true;
    struct CalculateGuard final
    {
        bool& active;
        ~CalculateGuard()
        {
            active = false;
        }
    } calculate_guard{m_impl->calculate_active};

    if (!m_impl->created || !m_impl->device.recording_active())
    {
        bool discarded = true;
        if (m_impl->world_queue_phase == WorldQueuePhase::Collecting)
            discarded = abort_world_queue();
        else if (m_impl->world_queue_phase == WorldQueuePhase::Sealed)
            discarded = consume_world_queue();
        R_ASSERT2(discarded, "R5 inactive world queue discard failed");
        return;
    }

    bool stale_queue_discarded = true;
    if (m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        stale_queue_discarded = abort_world_queue();
    else if (m_impl->world_queue_phase == WorldQueuePhase::Sealed)
        stale_queue_discarded = consume_world_queue();
    R_ASSERT2(stale_queue_discarded, "R5 stale world queue discard failed");
    if (!stale_queue_discarded || !reset_world_queue())
        return;

    m_impl->queued_view = m_impl->view;
    m_impl->queued_projection = m_impl->projection;
    const CEnvironment* environment_state =
        g_pGamePersistent ? &g_pGamePersistent->Environment() : nullptr;
    const CEnvDescriptorMixer* environment =
        environment_state ? environment_state->CurrentEnv : nullptr;
    const float far_plane = environment && std::isfinite(environment->far_plane) &&
                                    environment->far_plane > R_VIEWPORT_NEAR
                                ? environment->far_plane
                                : 1000.f;
    const float aspect =
        std::isfinite(Device.fASPECT) && Device.fASPECT > 0.f ? Device.fASPECT : (16.f / 9.f);
    m_impl->queued_hud_projection = Device.mProjectHud;
    if (!finite_matrix(m_impl->queued_hud_projection))
    {
        const float hud_fov = std::isfinite(psHUD_FOV) && psHUD_FOV > 0.f ? psHUD_FOV : 0.45f;
        m_impl->queued_hud_projection.build_projection(deg2rad(hud_fov * 83.f), aspect,
            R_VIEWPORT_NEAR, far_plane);
    }
    m_impl->queued_camera_projection.build_projection(deg2rad(83.f), aspect, R_VIEWPORT_NEAR,
        far_plane);
    Matrix4x4 identity = {};
    identity.elements[0] = 1.f;
    identity.elements[5] = 1.f;
    identity.elements[10] = 1.f;
    identity.elements[15] = 1.f;
    Fmatrix full_transform;
    full_transform.mul(m_impl->projection, m_impl->view);
    CFrustum world_frustum;
    world_frustum.CreateFromMatrix(full_transform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
    update_frame_environment(environment_state, m_impl->frame_environment);
    if (!xray::render::r5::valid_frame_environment(m_impl->frame_environment))
    {
        update_frame_environment(nullptr, m_impl->frame_environment);
    }
    for (std::size_t index = 0; index != m_impl->frame_environment_textures.size(); ++index)
    {
        m_impl->frame_environment_textures[index] =
            m_impl->environment_texture(m_impl->frame_environment.environment_textures[index],
                m_impl->environment_name_scratch[index]);
        m_impl->frame_environment_images.environment_textures[index] =
            m_impl->frame_environment_textures[index];
        m_impl->frame_environment_images.sky_textures[index] =
            m_impl->environment_texture(m_impl->frame_environment.sky_textures[index],
                m_impl->sky_name_scratch[index]);
        m_impl->frame_environment_images.cloud_textures[index] =
            m_impl->environment_texture(m_impl->frame_environment.cloud_textures[index],
                m_impl->cloud_name_scratch[index], false);
    }
    load_effect_images();
    load_requested_effect_textures();
    m_impl->visible_light_spatials.clear();
    if (g_SpatialSpace)
    {
        g_SpatialSpace->q_frustum(m_impl->visible_light_spatials, 0, STYPE_LIGHTSOURCE,
            world_frustum);
    }
    auto& visible_lights = m_impl->visible_lights_scratch;
    auto& collected_lights = m_impl->collected_lights_scratch;
    visible_lights.clear();
    collected_lights.clear();
    const std::size_t visible_light_capacity =
        m_impl->visible_light_spatials.size() + m_impl->light_adapters.size();
    if (visible_lights.capacity() < visible_light_capacity)
        visible_lights.reserve(visible_light_capacity);
    if (collected_lights.capacity() < visible_light_capacity)
        collected_lights.reserve(visible_light_capacity);
    const CDB::MODEL* static_model =
        g_pGameLevel ? g_pGameLevel->ObjectSpace.GetStaticModel() : nullptr;
    const CDB::TRI* static_triangles =
        g_pGameLevel ? g_pGameLevel->ObjectSpace.GetStaticTris() : nullptr;
    const Fvector* static_vertices =
        g_pGameLevel ? g_pGameLevel->ObjectSpace.GetStaticVerts() : nullptr;
    const auto append_frame_light = [&](R5Light& light)
    {
        const xray::render::r5::FrameLight& source = light.frame_light();
        visible_lights.push_back(source);
        if (!ps_r2_ls_flags.test(R2FLAG_GI) || source.hud)
            return;
        R5IndirectLightCache& cache = m_impl->indirect_light_cache[&light];
        if (cache.source_revision != light.revision() || cache.static_model != static_model ||
            cache.photons != ps_r2_GI_photons || cache.clip != ps_r2_GI_clip ||
            cache.reflection != ps_r2_GI_refl)
        {
            rebuild_r4_indirect_lights(cache, source, light.revision(),
                m_impl->indirect_light_collider, static_model,
                static_triangles, static_vertices);
        }
        visible_lights.insert(visible_lights.end(), cache.lights.begin(), cache.lights.end());
    };
    for (ISpatial* spatial : m_impl->visible_light_spatials)
    {
        R5Light* light = spatial ? dynamic_cast<R5Light*>(spatial->dcast_Light()) : nullptr;
        if (!light || !light->get_active() ||
            std::find(collected_lights.begin(), collected_lights.end(), light) !=
                collected_lights.end())
        {
            continue;
        }
        // R4 CLight_DB::add_light. They stay in the spatial database, where the
        // light on moving objects finds them.
        if (light->is_level_light() && !ps_r2_ls_flags.test(R2FLAG_R1LIGHTS))
            continue;
        collected_lights.push_back(light);
        append_frame_light(*light);
    }
    for (R5Light* light : m_impl->light_adapters)
    {
        if (!light || !light->get_active() || !light->get_hud_mode() ||
            std::find(collected_lights.begin(), collected_lights.end(), light) !=
                collected_lights.end())
        {
            continue;
        }
        collected_lights.push_back(light);
        append_frame_light(*light);
    }
    if (std::erase_if(visible_lights, [](const xray::render::r5::FrameLight& light)
            { return !xray::render::r5::valid_frame_light(light); }) != 0)
    {
        m_impl->report_omission_once("light with invalid parameters");
    }
    if (!m_impl->frame_lights.replace_reusing(visible_lights))
    {
        m_impl->frame_lights.clear();
        fail_world_collection();
        return;
    }
    setup_ms = finish_phase();
    const float visibility_fov =
        std::isfinite(Device.fFOV) && Device.fFOV > EPS_S ? Device.fFOV : 83.f;
    const float visibility_screen = static_cast<float>(std::max<u32>(Device.dwWidth, 1u)) *
                                    static_cast<float>(std::max<u32>(Device.dwHeight, 1u)) *
                                    _sqr(90.f / visibility_fov) *
                                    (EPS_S + ps_r__LOD);
    r_ssaDISCARD = _sqr(ps_r__ssaDISCARD) / visibility_screen;
    // r_dtex_range of R4. The console cannot change its 75.
    m_impl->near_range = 75.f * visibility_screen / (1024.f * 768.f);
    m_impl->tree_lod_start = _sqr(ps_r__GLOD_ssa_start / 3.f) / visibility_screen;
    m_impl->tree_lod_end = _sqr(ps_r__GLOD_ssa_end / 3.f) / visibility_screen;
    prepare_local_lights();
    m_impl->previous_tree_wind = m_impl->tree_wind;
    m_impl->previous_tree_wave = m_impl->tree_wave;
    const float tree_rotation_period = std::max(ps_r__Tree_w_rot, EPS_S);
    const float tree_rotation = PI_MUL_2 * Device.fTimeGlobal / tree_rotation_period;
    m_impl->tree_wind.set(_sin(tree_rotation), 0.f, _cos(tree_rotation), 0.f);
    m_impl->tree_wind.normalize();
    float tree_amplitude = ps_r__Tree_w_amp;
#ifdef TREE_WIND_EFFECT
    if (environment)
        tree_amplitude = environment->m_fTreeAmplitudeIntensity;
#endif
    m_impl->tree_wind.mul(tree_amplitude);
    m_impl->tree_wave.set(ps_r__Tree_Wave.x, ps_r__Tree_Wave.y, ps_r__Tree_Wave.z,
        Device.fTimeGlobal * ps_r__Tree_w_speed);
    m_impl->tree_wave.div(PI_MUL_2);

    auto& visible_sectors = m_impl->visible_sectors_scratch;
    visible_sectors.clear();
    if (visible_sectors.capacity() < m_impl->level_sectors.size())
        visible_sectors.reserve(m_impl->level_sectors.size());
    // The precise R4 portal traversal depends on its portal fade/HOM contract.
    // R5 does not implement those graph passes yet; using only its clipped
    // sector frusta made complete staircase and outdoor sectors alternate with
    // clear color under camera head-bob. Collect every sector conservatively
    // and retain ordinary camera-frustum plus GPU draw culling. Shared visuals
    // are still admitted once per frame by static_visits.
    for (const auto& sector : m_impl->level_sectors)
        visible_sectors.push_back({sector.get(), world_frustum});
    portal_ms = finish_phase();

    for (Impl::VisibleSector& visible : visible_sectors)
    {
        if (!visible.sector || !visible.sector->root)
        {
            m_impl->report_omission_once("level sector without a root visual");
            continue;
        }
        m_impl->static_collection_active = true;
        m_impl->static_frustum = &visible.frustum;
        m_impl->static_frustum_mask = visible.frustum.getMask();
        collect_visual_or_omit(visible.sector->root, identity, RenderDomain::World, 0);
    }
    m_impl->static_collection_active = false;
    m_impl->static_frustum = nullptr;
    static_submission_count = m_impl->world_queue_size;
    m_impl->world_queue_static_count = static_submission_count;
    static_ms = finish_phase();
    auto& visible_sector_set = m_impl->visible_sector_set_scratch;
    visible_sector_set.clear();
    if (visible_sector_set.capacity() < visible_sectors.size())
        visible_sector_set.reserve(visible_sectors.size());
    for (const Impl::VisibleSector& visible : visible_sectors)
        visible_sector_set.push_back(visible.sector);

    if (!m_impl->world_collection_failed && g_SpatialSpace)
    {
        auto& spatial_results = m_impl->spatial_results_scratch;
        spatial_results.clear();
        g_SpatialSpace->q_frustum(spatial_results, 0, STYPE_RENDERABLE, world_frustum);
        std::ranges::sort(spatial_results, std::less<const ISpatial*>{});
        begin_object_lights(spatial_results);
        dynamic_candidate_count = spatial_results.size();
        render_objects(spatial_results, true);
    }
    dynamic_ms = finish_phase();

    if (!m_impl->world_collection_failed)
    {
        const std::size_t occupied = m_impl->world_queue_size + m_impl->world_queue_lods.size();
        const std::size_t detail_capacity = occupied < xray::render::r5::R5GameplayMaxDraws ?
            xray::render::r5::R5GameplayMaxDraws - occupied : 0;
        if (!collect_detail_submissions(detail_capacity))
            fail_world_collection();
        detail_submission_count = m_impl->detail_submissions.size();
    }
    details_ms = finish_phase();

    const bool pp_menu = g_pGamePersistent && g_pGamePersistent->OnRenderPPUI_query();
    if (!m_impl->world_collection_failed && m_impl->device.recording_active() && !pp_menu && g_hud)
    {
        if (m_impl->hud_collection_active)
            fail_world_collection();
        else
        {
            m_impl->hud_collection_active = true;
            g_hud->Render_Last();
            set_Object(nullptr);
            m_impl->hud_displays.clear();
            m_impl->camera_displays.clear();
            if (g_hud->RenderActiveItemUIQuery())
            {
                r5_collect_displays(&m_impl->hud_displays);
                g_hud->RenderActiveItemUI();
            }
            if (g_hud->RenderCamAttachedUIQuery())
            {
                r5_collect_displays(&m_impl->camera_displays);
                g_hud->RenderCamAttachedUI();
            }
            r5_collect_displays(nullptr);
            m_impl->hud_collection_active = false;
            if (m_impl->world_queue_phase != WorldQueuePhase::Collecting ||
                !m_impl->device.recording_active())
            {
                fail_world_collection();
            }
        }
    }
    hud_ms = finish_phase();

    // Last, so that a full queue loses shadows before it loses something visible.
    m_impl->world_queue_caster_first = m_impl->world_queue_size;
    if (!m_impl->world_collection_failed && m_impl->device.recording_active())
        caster_object_count = collect_unseen_casters(identity);
    casters_ms = finish_phase();

    if (m_impl->world_collection_failed || !m_impl->device.recording_active())
    {
        m_impl->hud_collection_active = false;
        const bool aborted = abort_world_queue();
        R_ASSERT2(aborted, "R5 world queue collection abort failed");
        return;
    }
    const bool sealed = seal_world_queue();
    if (!sealed)
    {
        const bool aborted = abort_world_queue();
        R_ASSERT2(aborted, "R5 world queue seal rollback failed");
    }
    R_ASSERT2(sealed, "R5 world queue seal failed");
    seal_ms = finish_phase();
    if (sealed)
    {
        ++m_impl->calculate_profile_count;
        const double total_ms =
            std::chrono::duration<double, std::milli>(CalculateClock::now() - calculate_begin)
                .count();
        const bool slow = total_ms >= 100.0;
        if (slow)
            ++m_impl->calculate_slow_count;
        if ((slow && m_impl->calculate_slow_count <= 8) ||
            (m_impl->calculate_profile_count % 60u) == 0)
        {
            Msg("* R5 XRAY_R5_WORLD_PROFILE: frame=%llu total=%.3f ms "
                "setup_lights=%.3f portals=%.3f static=%.3f dynamic_skinning=%.3f "
                "details=%.3f hud=%.3f seal=%.3f object_light=%.3f object_traces=%u "
                "casters=%.3f caster_draws=%zu caster_objects=%zu "
                "sectors=%zu static_draws=%zu "
                "dynamic_candidates=%zu detail_draws=%zu total_draws=%zu%s",
                static_cast<unsigned long long>(m_impl->calculate_profile_count), total_ms,
                setup_ms, portal_ms, static_ms, dynamic_ms, details_ms, hud_ms, seal_ms,
                m_impl->object_light_ms, m_impl->object_traces, casters_ms,
                m_impl->world_queue_size - m_impl->world_queue_caster_first,
                caster_object_count, visible_sectors.size(), static_submission_count, dynamic_candidate_count,
                detail_submission_count,
                m_impl->world_queue_size + detail_submission_count,
                slow ? " SLOW" : "");
            FlushLog();
        }
    }
}

static xray::render::r5::R5SunCascadeInput sun_cascade_view(const float (&sun_direction)[3])
{
    const auto vector = [](const Fvector& value) {
        return std::array{value.x, value.y, value.z};
    };
    const float vertical_fov =
        std::isfinite(Device.fFOV) && Device.fFOV > EPS_S ? Device.fFOV : 67.f;
    const float width = static_cast<float>(Device.dwWidth);
    const float height = static_cast<float>(Device.dwHeight);
    xray::render::r5::R5SunCascadeInput input;
    input.camera_position = vector(Device.vCameraPosition);
    input.camera_forward = vector(Device.vCameraDirection);
    input.camera_right = vector(Device.vCameraRight);
    input.camera_up = vector(Device.vCameraTop);
    input.sun_direction = {sun_direction[0], sun_direction[1], sun_direction[2]};
    input.tangent_half_vertical_fov = std::tan(deg2rad(vertical_fov * .5f));
    input.aspect_ratio = height > 0.f ? width / height : 1.f;
    input.near_distance = .1f;
    return input;
}

// Without light from the sun R4 draws neither its shadow maps nor its shafts.
static bool sun_shines(const xray::render::r5::FrameEnvironment& environment)
{
    const float (&color)[3] = environment.sun_color;
    return color[0] + color[1] + color[2] > EPS;
}

// need_to_render_sunshafts. R4 also asks r2_advanced_pp, which is no setting: it
// is on for every renderer that R5 follows.
static float sun_shafts_intensity(const xray::render::r5::FrameEnvironment& environment)
{
    const bool enabled =
        ps_sunshafts_mode == R2SS_VOLUMETRIC || ps_sunshafts_mode == R2SS_COMBINE_SUNSHAFTS;
    return enabled && sun_shines(environment) && environment.sun_shafts_intensity >= .0001f ?
        environment.sun_shafts_intensity : 0.f;
}

static xray::render::r5::R5SunCascadeSettings sun_cascade_settings(
    const xray::render::r5::FrameEnvironment& environment)
{
    auto settings = xray::render::r5::default_r5_sun_cascade_settings();
    settings.last_covers_camera = sun_shafts_intensity(environment) > 0.f;
    return settings;
}

// Only the camera sees the light on an object, so that objects which merely cast
// a shadow must not use up its rays.
void R5RenderInterface::render_objects(const xr_vector<ISpatial*>& objects, bool seen)
{
    CObject* const viewer = g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr;
    const auto& sectors = m_impl->visible_sector_set_scratch;
    for (ISpatial* const spatial : objects)
    {
        if (!spatial)
            continue;
        spatial->spatial_updatesector();
        if (!spatial->spatial.sector ||
            std::find(sectors.begin(), sectors.end(),
                spatial->spatial.sector) == sectors.end())
        {
            continue;
        }
        IRenderable* renderable = spatial->dcast_Renderable();
        if (!renderable)
            continue;
        const bool previous_force_exact_bones = m_impl->dynamic_force_exact_bones;
        m_impl->dynamic_force_exact_bones =
            !spatial->canOptimizeCalculateBones() ||
            Device.CalcSSADynamic(spatial->spatial.sphere.P, spatial->spatial.sphere.R) >=
                r4_default_bone_calculation_ssa;
        m_impl->object_may_trace = seen;
        m_impl->shadow_phase = !seen;
        set_Object(renderable);
        const std::size_t first_draw = m_impl->world_queue_size;
        renderable->renderable_Render();
        if (viewer && renderable == viewer->dcast_Renderable())
        {
            m_impl->camera_only_draws = {first_draw, m_impl->world_queue_size};
            const std::size_t particles = m_impl->particle_submissions.size();
            m_impl->shadow_phase = true;
            renderable->renderable_Render();
            m_impl->shadow_phase = false;
            m_impl->shadow_only_draws = {
                m_impl->camera_only_draws.end, m_impl->world_queue_size};
            m_impl->particle_submissions.resize(particles);
        }
        set_Object(nullptr);
        m_impl->shadow_phase = false;
        m_impl->object_may_trace = true;
        m_impl->dynamic_force_exact_bones = previous_force_exact_bones;
        if (m_impl->world_collection_failed || !m_impl->device.recording_active())
            break;
    }
}

std::size_t R5RenderInterface::collect_unseen_casters(const Matrix4x4& identity)
{
    m_impl->light_view_spatials.clear();
    collect_sun_casters(identity);
    collect_rain_blockers(identity);
    // Geometry outside the camera view still blocks lights that shine into it.
    // The GPU discards these draws for the camera.
    auto& caster_frusta = m_impl->caster_frusta_scratch;
    caster_frusta.clear();
    // A stream of the GPU holds 65,536 draws. Its bounds are looser than these
    // frusta, so that the maps of the last lights give way at half of that.
    constexpr std::size_t maximum_caster_draws = xray::render::r5::R5GameplayMaxDraws / 2;
    m_impl->level_draw_visits = 0;
    for (Impl::LocalLightView& view : m_impl->local_light_views)
    {
        if (!view.tile)
            continue;
        if (m_impl->level_draw_visits + m_impl->light_view_spatials.size() >=
            maximum_caster_draws)
        {
            view.tile.reset();
            m_impl->report_omission_once("local shadow beyond the draw limit of the frame");
            continue;
        }
        Fmatrix transform;
        for (std::size_t row = 0; row != 4; ++row)
        {
            for (std::size_t column = 0; column != 4; ++column)
                transform.m[column][row] = view.projection.view_projection[row * 4 + column];
        }
        CFrustum& frustum = caster_frusta.emplace_back();
        frustum.CreateFromMatrix(transform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
        collect_casters(frustum, identity);
    }
    m_impl->static_collection_active = false;
    m_impl->static_frustum = nullptr;

    const auto& seen = m_impl->spatial_results_scratch;
    auto& casters = m_impl->light_view_spatials;
    std::ranges::sort(casters, std::less<const ISpatial*>{});
    casters.erase(std::unique(casters.begin(), casters.end()), casters.end());
    std::erase_if(casters, [&seen](const ISpatial* caster) {
        return std::ranges::binary_search(seen, caster, std::less<const ISpatial*>{});
    });
    render_objects(casters, false);
    return casters.size();
}

static CFrustum caster_frustum(const xray::render::r5::R5SunCasterVolume& volume)
{
    std::array<Fplane, FRUSTUM_MAXPLANES> planes;
    static_assert(std::tuple_size_v<decltype(volume.planes)> <= FRUSTUM_MAXPLANES);
    for (std::size_t index = 0; index != volume.plane_count; ++index)
    {
        const auto& plane = volume.planes[index];
        planes[index].n.set(plane[0], plane[1], plane[2]);
        planes[index].d = plane[3];
    }
    CFrustum frustum;
    frustum.CreateFromPlanes(planes.data(), static_cast<int>(volume.plane_count));
    return frustum;
}

void R5RenderInterface::collect_sun_casters(const Matrix4x4& identity)
{
    m_impl->sun_has_casters = false;
    xray::render::r5::R5SunCasterVolume volume;
    if (!sun_shines(m_impl->frame_environment) ||
        !xray::render::r5::build_r5_sun_caster_volume(
            sun_cascade_view(m_impl->frame_environment.sun_direction),
            sun_cascade_settings(m_impl->frame_environment), volume))
    {
        return;
    }
    m_impl->sun_has_casters = true;
    collect_casters(caster_frustum(volume), identity);
}

// What stands above the visible ground keeps it dry, and stops the drops. R4
// render_rain collects no objects either.
void R5RenderInterface::collect_rain_blockers(const Matrix4x4& identity)
{
    constexpr float straight_down[3] = {0.f, -1.f, 0.f};
    xray::render::r5::R5SunCascadeSettings settings;
    settings.split_distances = {.25f * ps_r3_dyn_wet_surf_far,
        .5f * ps_r3_dyn_wet_surf_far, ps_r3_dyn_wet_surf_far};
    // The size of the map, which decides how far beside the view it is read.
    settings.resolutions = {256, 256, 256};
    settings.distance_toward_sun = 1000.f;
    xray::render::r5::R5SunCasterVolume volume;
    if (m_impl->frame_environment.rain_density >= EPS_L &&
        xray::render::r5::build_r5_sun_caster_volume(
            sun_cascade_view(straight_down), settings, volume))
    {
        collect_level_geometry(caster_frustum(volume), identity);
    }
}

void R5RenderInterface::collect_level_geometry(
    const CFrustum& frustum, const Matrix4x4& identity)
{
    m_impl->static_collection_active = true;
    for (const auto& sector : m_impl->level_sectors)
    {
        if (!sector || !sector->root)
            continue;
        m_impl->static_frustum = &frustum;
        m_impl->static_frustum_mask = frustum.getMask();
        collect_visual_or_omit(sector->root, identity, RenderDomain::World, 0);
    }
    m_impl->static_frustum = nullptr;
}

void R5RenderInterface::collect_casters(
    const CFrustum& frustum, const Matrix4x4& identity)
{
    collect_level_geometry(frustum, identity);
    if (!g_SpatialSpace)
        return;
    auto& casters = m_impl->caster_spatials_scratch;
    g_SpatialSpace->q_frustum(casters, 0, STYPE_RENDERABLE, frustum);
    m_impl->light_view_spatials.insert(
        m_impl->light_view_spatials.end(), casters.begin(), casters.end());
}

void R5RenderInterface::append_transparent_surface(
    std::size_t index, const xray::render::r5::R5GameplayDrawInput& input)
{
    using namespace xray::render::r5;
    const WorldSubmission& submission = m_impl->world_queue[index];
    if (r5_needs_baked_light(input.flags) &&
        submission.flags != WorldSubmissionFlags::DeferredStaticLmh)
    {
        m_impl->report_omission_once("transparent level surface has no baked light");
        return;
    }
    auto& images = m_impl->frame_environment_images;
    if (const R5Reflection reflection = r5_reflection(input.flags);
        reflection != R5Reflection::Environment)
    {
        const std::size_t cube = static_cast<std::size_t>(reflection) - 1;
        images.reflections[cube] = m_impl->environment_texture(
            std::string(R5ReflectionTextures[cube]), m_impl->rain_name_scratch);
        // A missing cube leaves the neutral one.
        if (valid_handle_value(images.reflections[cube]) &&
            !m_impl->device.sampled_image_ready(images.reflections[cube]))
        {
            return;
        }
    }
    if (!m_impl->device.sampled_image_ready(m_impl->world_queue_material[index]->texture()))
        return;

    if (r5_transparent_kind(input.flags) == R5TransparentKind::PdaScreen)
        m_impl->device.replay_captured_ui();

    // R4 sorts by the center of the bounding sphere.
    Fvector center = {input.bounding_sphere[0], input.bounding_sphere[1],
        input.bounding_sphere[2]};
    if (m_impl->world_queue_is_dynamic[index])
    {
        const auto& dynamic = m_impl->world_queue_dynamic[index];
        Fbox bounds;
        bounds.invalidate();
        const auto extend = [&bounds](const auto& vertices) {
            for (const auto& vertex : vertices)
                bounds.modify({vertex.position[0], vertex.position[1], vertex.position[2]});
        };
        if (!dynamic.deferred_vertices.empty())
            extend(dynamic.deferred_vertices);
        else
            extend(dynamic.sampled_vertices);
        bounds.getcenter(center);
        restore_matrix(submission.model).transform_tiny(center);
    }
    const auto& material = m_impl->world_queue_material[index];
    const R5OrderedDrawKey order = {submission.domain != RenderDomain::World,
        (input.flags & R5GameplayDrawSorted) != 0,
        Device.vCameraPosition.distance_to_sqr(center)};
    m_impl->transparent_draws_scratch.push_back({order, input});

    const auto distortion =
        r5_distortion(m_impl->materials[material->registry_index()].shader_identity);
    if (!distortion)
        return;
    const auto shape = distortion->texture.empty() ? material :
        acquire_world_material("models\\xdistort", std::string(distortion->texture).c_str());
    if (!shape || !m_impl->device.sampled_image_ready(shape->texture()))
        return;
    auto& draw = m_impl->distortion_draws_scratch.emplace_back(order, input);
    draw.input.material_index = shape->handle().slot;
    draw.input.flags = (input.flags & (R5GameplayDrawDomainMask | R5GameplayDrawDynamicGeometry)) |
        r5_distortion_flags(*distortion, R5TransparentKind::Faded);
}

std::shared_ptr<const SampledOpaqueMaterialRecord> R5RenderInterface::effect_material(
    const shared_str& texture)
{
    const auto [entry, added] = m_impl->effect_materials.try_emplace(texture);
    if (added)
    {
        entry->second = acquire_world_material("models\\selflight", *texture);
        if (!entry->second)
            Msg("! R5 cannot load the effect texture '%s'", *texture);
    }
    return entry->second;
}

void R5RenderInterface::load_requested_effect_textures()
{
    for (const shared_str& texture : r5_take_requested_effect_textures())
        effect_material(texture);
}

void R5RenderInterface::load_effect_images()
{
    auto& images = m_impl->frame_environment_images;
    for (const auto& image : xray::render::r5::R5FixedEnvironmentImages)
    {
        images.*image.member = m_impl->environment_texture(
            std::string(image.texture), m_impl->rain_name_scratch, false, image.layers);
    }
    const auto& render_target = static_cast<const R5RenderTarget&>(*m_impl->device.render_target());
    for (std::size_t index = 0; index != images.color_maps.size(); ++index)
    {
        const shared_str& name = render_target.color_map(index);
        images.color_maps[index] = name.size() ?
            m_impl->environment_texture(*name, m_impl->rain_name_scratch, false) : TextureHandle{};
    }
}

void R5RenderInterface::append_sky_effects()
{
    using namespace xray::render::r5;
    m_impl->flare_inputs_scratch.clear();
    m_impl->sky_meshes.clear();
    R5SkyEffects& effects = r5_sky_effects();
    effects = {};
    if (!g_pGameLevel || !g_pGamePersistent)
        return;
    CEnvironment& environment = g_pGamePersistent->Environment();
    if (environment.eff_LensFlare)
    {
        environment.eff_LensFlare->Render(TRUE, FALSE, FALSE);
        if (ps_r2_anomaly_flags.test(R2_AN_FLAG_FLARES) && ps_r2_heatvision == 0)
            environment.eff_LensFlare->Render(FALSE, TRUE, TRUE);
    }
    if (environment.eff_Thunderbolt)
        environment.eff_Thunderbolt->Render();

    // The draws point into the meshes, so these must not move.
    std::vector<R5SpriteMesh> tracers = r5_take_tracers();
    m_impl->sky_meshes.reserve(
        1 + effects.lightning_glows.size() + effects.flares.size() + tracers.size() +
        m_impl->hud_displays.size() + m_impl->camera_displays.size());
    const auto draw = [&](R5SpriteMesh mesh, R5OrderedStream stream, R5TransparentKind kind,
                          R5DrawBlend blend = R5DrawBlend::AlphaAdd)
        -> std::optional<R5GameplayDrawInput> {
        if (mesh.indices.empty() || !mesh.texture.size())
            return std::nullopt;
        const auto material = effect_material(mesh.texture);
        if (!material || !m_impl->device.sampled_image_ready(material->texture()))
            return std::nullopt;
        const R5SpriteMesh& stored = m_impl->sky_meshes.emplace_back(std::move(mesh));
        R5GameplayDrawInput input;
        input.material_index = material->handle().slot;
        input.world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        input.previous_world = input.world;
        input.bounding_sphere[3] = -1.f;
        input.index_count = static_cast<std::uint32_t>(stored.indices.size());
        input.family = R5GameplayShaderFamily::Particle;
        input.flags = r5_ordered_draw_flags(stream, blend) |
            (static_cast<std::uint32_t>(kind) << R5GameplayDrawKindShift);
        input.dynamic_canonical_vertices = stored.vertices;
        input.dynamic_indices = stored.indices;
        return input;
    };
    // R4 draws lightning right before the forward surfaces.
    const auto behind = [&](const std::optional<R5GameplayDrawInput>& input) {
        if (input)
            m_impl->transparent_draws_scratch.push_back(
                {{.distance_squared = std::numeric_limits<float>::max()}, *input});
    };
    if (effects.lightning)
        behind(draw(std::move(*effects.lightning), R5OrderedStream::Transparent,
            R5TransparentKind::Plain));
    for (const R5SkySprite& sprite : effects.lightning_glows)
        behind(draw(r5_sky_sprite_mesh(sprite), R5OrderedStream::Transparent,
            R5TransparentKind::PlainSky));
    // R4 draws the displays of devices before the forward surfaces of the HUD.
    const auto draw_displays = [&](std::vector<R5SpriteMesh>& displays, RenderDomain domain) {
        for (R5SpriteMesh& mesh : displays)
        {
            if (auto input = draw(std::move(mesh), R5OrderedStream::Transparent,
                    R5TransparentKind::Plain, R5DrawBlend::Alpha))
            {
                input->flags |= static_cast<std::uint32_t>(domain);
                m_impl->transparent_draws_scratch.push_back({{.hud = true,
                    .distance_squared = std::numeric_limits<float>::max()}, *input});
            }
        }
        displays.clear();
    };
    draw_displays(m_impl->hud_displays, RenderDomain::Hud);
    draw_displays(m_impl->camera_displays, RenderDomain::CameraAttachedHud);
    // R4 draws tracers over the finished image, but still behind what hides them.
    for (R5SpriteMesh& mesh : tracers)
    {
        if (const auto input = draw(std::move(mesh), R5OrderedStream::Transparent,
                R5TransparentKind::Plain))
        {
            m_impl->transparent_draws_scratch.push_back(
                {{.hud = true, .sorted = true, .distance_squared = -1.f}, *input});
        }
    }
    for (const R5SkySprite& sprite : effects.flares)
    {
        if (const auto input = draw(r5_sky_sprite_mesh(sprite), R5OrderedStream::Flares,
                R5TransparentKind::Plain))
        {
            m_impl->flare_inputs_scratch.push_back(*input);
        }
    }

    auto& images = m_impl->frame_environment_images;
    images.sun_disc = {};
    if (effects.sun && effects.sun->texture.size())
    {
        if (const auto material = effect_material(effects.sun->texture))
            images.sun_disc = material->texture();
    }
    if (!m_impl->device.sampled_image_ready(images.sun_disc))
        effects.sun.reset();
}

void R5RenderInterface::append_wallmark_inputs(
    std::vector<xray::render::r5::R5GameplayDrawInput>& inputs)
{
    using namespace xray::render::r5;
    // Bounds the upload of one frame to about 5 MiB.
    constexpr std::size_t max_frame_vertices = 98'304;
    const std::array<float, 3> camera = {
        Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z};
    auto& batches = m_impl->wallmark_batches;
    std::size_t vertex_count = 0;
    for (const auto& batch : batches)
        vertex_count += batch.vertices.size();
    {
        const std::lock_guard lock(m_impl->wallmark_mutex);
        m_impl->static_wallmarks.remove_expired(Device.fTimeGlobal);
        for (const auto& mark : m_impl->static_wallmarks.marks())
        {
            Fvector center = {mark.center[0], mark.center[1], mark.center[2]};
            const float distance_squared = Device.vCameraPosition.distance_to_sqr(center) + EPS;
            if (_sqr(mark.radius) / distance_squared < r_ssaDISCARD / 4.f ||
                vertex_count + mark.vertices.size() > max_frame_vertices ||
                !ViewBase.testSphere_dirty(center, mark.radius))
            {
                continue;
            }
            std::vector<R5CanonicalVertex>& vertices = r5_wallmark_batch(batches, mark.texture);
            const std::size_t first = vertices.size();
            r5_append_facing_wallmark(
                mark, r5_wallmark_age(mark, Device.fTimeGlobal), camera, vertices);
            vertex_count += vertices.size() - first;
        }
    }
    std::size_t largest = 0;
    for (const auto& batch : batches)
        largest = std::max(largest, batch.vertices.size());
    for (std::size_t index = m_impl->wallmark_indices.size(); index < largest; ++index)
        m_impl->wallmark_indices.push_back(static_cast<std::uint32_t>(index));
    for (const auto& batch : batches)
    {
        if (batch.vertices.empty())
            continue;
        const auto material = effect_material(batch.texture);
        // The white fallback would brighten the wall.
        if (!material || !m_impl->device.sampled_image_ready(material->texture()))
            continue;
        R5GameplayDrawInput input;
        input.material_index = material->handle().slot;
        input.world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        input.previous_world = input.world;
        input.index_count = static_cast<std::uint32_t>(batch.vertices.size());
        input.flags = r5_ordered_draw_flags(R5OrderedStream::Wallmarks, R5DrawBlend::Multiply2x);
        input.dynamic_canonical_vertices = batch.vertices;
        input.dynamic_indices = std::span(m_impl->wallmark_indices).first(batch.vertices.size());
        inputs.push_back(input);
    }
}

void R5RenderInterface::Render()
{
    if (!m_impl->created || !m_impl->device.recording_active())
    {
        if (m_impl->world_queue_phase == WorldQueuePhase::Sealed)
        {
            const bool discarded = consume_world_queue();
            R_ASSERT2(discarded, "R5 inactive-frame sealed queue discard failed");
        }
        return;
    }
    if (g_pGamePersistent && g_pGamePersistent->OnRenderPPUI_query())
    {
        m_impl->device.request_gameplay_graph(false);
        if (m_impl->world_queue_phase == WorldQueuePhase::Sealed)
        {
            const bool discarded = consume_world_queue();
            R_ASSERT2(discarded, "R5 menu-frame sealed queue discard failed");
        }
        g_pGamePersistent->OnRenderPPUI_main();
        return;
    }

    if (m_impl->world_queue_phase != WorldQueuePhase::Sealed)
        return;

    m_impl->device.request_gameplay_graph(true);

    std::vector<xray::render::r5::R5GameplayDrawInput>& gameplay_inputs =
        m_impl->gameplay_inputs_scratch;
    gameplay_inputs.clear();
    auto& moving_casters = m_impl->moving_casters_scratch;
    moving_casters.clear();
    m_impl->previous_rigid_casters.swap(m_impl->rigid_casters);
    m_impl->rigid_casters.clear();
    std::vector<xray::render::r5::R5GameplayDrawInput>& level_decals =
        m_impl->level_decal_inputs_scratch;
    std::vector<xray::render::r5::R5GameplayDrawInput>& water_inputs =
        m_impl->water_inputs_scratch;
    std::vector<Impl::OrderedDraw>& transparent_draws =
        m_impl->transparent_draws_scratch;
    std::vector<Impl::OrderedDraw>& distortion_draws = m_impl->distortion_draws_scratch;
    level_decals.clear();
    water_inputs.clear();
    transparent_draws.clear();
    distortion_draws.clear();
    const auto& images = m_impl->frame_environment_images;
    const bool water_ready = m_impl->device.sampled_image_ready(images.water_normal) &&
        m_impl->device.sampled_image_ready(images.water_distortion) &&
        m_impl->device.sampled_image_ready(images.water_foam);
    const std::size_t seen_draws =
        std::min(m_impl->world_queue_size, m_impl->world_queue_caster_first);
    const xray::render::r5::R5GameplayDrawCounts requested_draws = {seen_draws,
        m_impl->world_queue_lods.size(), m_impl->particle_submissions.size(),
        m_impl->detail_submissions.size(), m_impl->world_queue_size - seen_draws};
    const xray::render::r5::R5GameplayDrawCounts draws =
        xray::render::r5::clamp_r5_gameplay_draws(requested_draws);
    if (draws.total() != requested_draws.total() && !m_impl->gameplay_draw_limit_reported)
    {
        m_impl->gameplay_draw_limit_reported = true;
        Msg("! R5 gameplay draw limit: requested=%zu limit=%u dropped lods=%zu particles=%zu "
            "details=%zu casters=%zu",
            requested_draws.total(), xray::render::r5::R5GameplayMaxDraws,
            requested_draws.lods - draws.lods, requested_draws.particles - draws.particles,
            requested_draws.details - draws.details, requested_draws.casters - draws.casters);
    }
    if (gameplay_inputs.capacity() < draws.total())
        gameplay_inputs.reserve(draws.total());
    for (std::size_t index = 0; index < draws.world + draws.casters; ++index)
    {
        const WorldSubmission& submission = m_impl->world_queue[index];
        if (!valid_handle_value(submission.material))
            continue;
        xray::render::r5::R5GameplayDrawInput input;
        MeshHandle geometry;
        input.material_index = valid_handle_value(submission.material)
                                   ? submission.material.slot
                                   : xray::render::r5::R5GameplayInvalidIndex;
        std::copy_n(submission.model.elements, 16, input.world.begin());
        input.previous_world = input.world;
        input.first_index = submission.first_index;
        input.index_count = submission.index_count;
        input.vertex_offset = submission.vertex_offset;
        input.bounding_sphere[3] = -1.f;
        input.flags = static_cast<std::uint32_t>(submission.domain) &
                      xray::render::r5::R5GameplayDrawDomainMask;
        if (submission.domain != RenderDomain::World)
            input.family = xray::render::r5::R5GameplayShaderFamily::Hud;
        if (m_impl->world_queue_is_dynamic[index])
        {
            const Impl::DynamicWorldGeometry& dynamic = m_impl->world_queue_dynamic[index];
            if (!dynamic.deferred_vertices.empty())
            {
                input.dynamic_vertex_layout = xray::render::r5::vertex_deferred_model_layout();
                input.dynamic_vertex_bytes = std::as_bytes(std::span(dynamic.deferred_vertices));
                if (submission.domain == RenderDomain::World)
                    input.family = xray::render::r5::R5GameplayShaderFamily::SkinnedOpaque;
            }
            else if (!dynamic.sampled_vertices.empty())
            {
                input.dynamic_vertex_layout = xray::render::r5::vertex_position_texcoord_layout();
                input.dynamic_vertex_bytes = std::as_bytes(std::span(dynamic.sampled_vertices));
            }
            else
                continue;
            input.dynamic_indices = dynamic.indices;
            input.first_index = 0;
            input.index_count = static_cast<std::uint32_t>(dynamic.indices.size());
            input.vertex_offset = 0;
            if ((m_impl->sun_has_casters || !m_impl->caster_frusta_scratch.empty()) &&
                !dynamic.deferred_vertices.empty())
            {
                // Without bounds, each shadow map would draw every character.
                Fbox bounds;
                bounds.invalidate();
                for (const VertexDeferredModel& vertex : dynamic.deferred_vertices)
                    bounds.modify(vertex.position[0], vertex.position[1], vertex.position[2]);
                Fvector center;
                bounds.getcenter(center);
                const Fmatrix world = restore_matrix(submission.model);
                const float radius = bounds.min.distance_to(bounds.max) * .5f *
                    std::max({world.i.magnitude(), world.j.magnitude(), world.k.magnitude()});
                world.transform_tiny(center);
                input.bounding_sphere = {center.x, center.y, center.z, radius};
            }
        }
        else if (submission.flags == WorldSubmissionFlags::DeferredStaticLmh)
        {
            geometry = submission.deferred_mesh;
            input.first_index = submission.deferred_slice.first_index;
            input.index_count = submission.deferred_slice.index_count;
        }
        else if (submission.flags == WorldSubmissionFlags::Tree)
        {
            geometry = submission.mesh;
            const Impl::TreeWorldSubmission& tree = m_impl->world_queue_tree[index];
            static_assert(sizeof(tree.transform) == sizeof(input.world));
            std::memcpy(input.world.data(), &tree.transform,
                sizeof(tree.transform));
            input.previous_world = input.world;
            input.first_index = tree.slice.first_index;
            input.index_count = tree.slice.index_count;
            input.family = xray::render::r5::R5GameplayShaderFamily::Tree;
            if (tree.static_tree)
                input.flags |= xray::render::r5::R5GameplayDrawTreeStatic;
            const float scale_bias_correction = ps_r__Tree_SBC * 1.3333f;
            for (std::size_t component = 0; component != 4; ++component)
            {
                input.vegetation_color_scale[component] =
                    scale_bias_correction * tree.color_scale[component];
                input.vegetation_color_bias[component] =
                    scale_bias_correction * tree.color_bias[component];
            }
            input.bounding_sphere = {tree.sphere_center.x, tree.sphere_center.y,
                tree.sphere_center.z, tree.sphere_radius};
        }
        else
            geometry = submission.mesh;
        if (submission.flags != WorldSubmissionFlags::Tree && m_impl->world_queue_geometry[index])
        {
            const auto& bounds = m_impl->world_queue_geometry[index]->bounds();
            Fvector center;
            center.set(bounds.sphere_center[0], bounds.sphere_center[1], bounds.sphere_center[2]);
            const Fmatrix world = restore_matrix(submission.model);
            world.transform_tiny(center);
            const float scale =
                std::max({world.i.magnitude(), world.j.magnitude(), world.k.magnitude()});
            input.bounding_sphere = {center.x, center.y, center.z, bounds.sphere_radius * scale};
        }
        if (!m_impl->world_queue_is_dynamic[index] && !valid_handle_value(geometry))
            continue;
        if (!m_impl->world_queue_is_dynamic[index])
            input.geometry_index = geometry.slot;
        if (input.index_count == 0)
            continue;
        // R4 rimp_select_sh_static and rimp_select_sh_dynamic.
        Fvector center;
        center.set(input.world[12], input.world[13], input.world[14]);
        if (input.bounding_sphere[3] >= 0.f)
            center.set(input.bounding_sphere[0], input.bounding_sphere[1], input.bounding_sphere[2]);
        if (Device.vCameraPosition.distance_to(center) - std::max(input.bounding_sphere[3], 0.f) <
            m_impl->near_range)
            input.flags |= xray::render::r5::R5GameplayDrawNear;
        const bool unseen = index >= m_impl->world_queue_caster_first;
        if (!unseen && submission.flags != WorldSubmissionFlags::Tree)
        {
            // Static surfaces have baked light. Only their glass uses this.
            const R5ObjectLight& light =
                m_impl->object_lights[index < m_impl->world_queue_static_count ?
                    0 : m_impl->world_queue_object_light[index]];
            input.vegetation_color_scale = light.positive_and_hemi;
            input.vegetation_color_bias = light.negative_and_sun;
            if (index >= m_impl->world_queue_static_count)
                input.flags |= xray::render::r5::R5GameplayDrawObjectLight;
        }
        const auto& record = m_impl->world_queue_geometry[index];
        const auto& material = m_impl->world_queue_material[index];
        std::uint32_t ordered_flags = material ?
            m_impl->materials[material->registry_index()].ordered_flags : 0;
        // Decals, water, and glass cast no shadow here.
        if (unseen && ordered_flags != 0)
            continue;
        if (xray::render::r5::r5_draw_stream(ordered_flags) ==
            xray::render::r5::R5OrderedStream::Transparent)
        {
            input.flags |= ordered_flags;
            append_transparent_surface(index, input);
            continue;
        }
        if (!record || submission.domain != RenderDomain::World)
            ordered_flags = 0;
        input.flags |= ordered_flags;
        if (m_impl->camera_only_draws.contains(index))
            input.flags |= xray::render::r5::R5GameplayDrawCameraOnly;
        if (unseen || m_impl->shadow_only_draws.contains(index))
        {
            if (ordered_flags != 0)
                continue;
            input.flags |= xray::render::r5::R5GameplayDrawShadowOnly;
        }
        if (ordered_flags == 0)
        {
            gameplay_inputs.push_back(input);
            if (submission.domain == RenderDomain::World &&
                !m_impl->world_queue_is_level[index] &&
                !m_impl->camera_only_draws.contains(index))
            {
                if (m_impl->world_queue_is_dynamic[index] ||
                    submission.flags == WorldSubmissionFlags::Tree)
                    moving_casters.push_back(input.bounding_sphere);
                else
                {
                    std::uint64_t hash = (std::uint64_t{input.geometry_index} << 32U) ^
                        input.first_index;
                    for (const float element : input.world)
                        hash = (hash ^ std::bit_cast<std::uint32_t>(element)) * 0x100000001b3U;
                    m_impl->rigid_casters.emplace(hash, input.bounding_sphere);
                }
            }
        }
        else if (!xray::render::r5::r5_is_water(ordered_flags))
            level_decals.push_back(input);
        else if (submission.flags != WorldSubmissionFlags::DeferredStaticLmh)
        {
            m_impl->report_omission_once("water has no baked vertex light");
        }
        else if (water_ready &&
            m_impl->device.sampled_image_ready(material->texture()))
        {
            water_inputs.push_back(input);
        }
    }
    for (const Impl::DetailSubmission& source :
         std::span(m_impl->detail_submissions).first(draws.details))
    {
        if (source.resource_index >= m_impl->detail_resources.size())
            continue;
        const Impl::DetailResource& resource =
            m_impl->detail_resources[source.resource_index];
        if (!valid_handle_value(resource.mesh) || !resource.material)
            continue;
        xray::render::r5::R5GameplayDrawInput input;
        input.geometry_index = resource.mesh.slot;
        input.material_index = resource.material->handle().slot;
        std::copy_n(source.world.elements, 16, input.world.begin());
        input.previous_world = input.world;
        input.bounding_sphere = source.bounding_sphere;
        input.vegetation_color_scale = source.wind_and_hemi;
        input.vegetation_color_bias = source.wave_and_phase;
        input.index_count = resource.index_count;
        input.family = xray::render::r5::R5GameplayShaderFamily::Detail;
        gameplay_inputs.push_back(input);
    }
    static constexpr std::array<std::uint32_t, 6> lod_indices = {
        0, 1, 2, 2, 1, 3};
    for (const Impl::LodWorldSubmission& source :
         std::span(m_impl->world_queue_lods).first(draws.lods))
    {
        if (!source.material)
            continue;
        xray::render::r5::R5GameplayDrawInput input;
        input.material_index = source.material->handle().slot;
        input.world = {1, 0, 0, 0, 0, 1, 0, 0,
            0, 0, 1, 0, 0, 0, 0, 1};
        input.previous_world = input.world;
        input.bounding_sphere = {source.sphere_center.x,
            source.sphere_center.y, source.sphere_center.z,
            source.sphere_radius};
        input.index_count = static_cast<std::uint32_t>(lod_indices.size());
        input.family = xray::render::r5::R5GameplayShaderFamily::Lod;
        input.dynamic_canonical_vertices = source.canonical_vertices;
        input.dynamic_indices = lod_indices;
        gameplay_inputs.push_back(input);
    }
    // Ordered streams follow all other inputs of the scene.
    append_wallmark_inputs(gameplay_inputs);
    gameplay_inputs.insert(gameplay_inputs.end(), level_decals.begin(), level_decals.end());
    gameplay_inputs.insert(gameplay_inputs.end(), water_inputs.begin(), water_inputs.end());
    for (const Impl::ParticleSubmission& source : m_impl->particle_submissions)
    {
        if (!source.material || source.vertices.empty() || source.indices.empty())
            continue;
        xray::render::r5::R5GameplayDrawInput input;
        input.material_index = source.material->handle().slot;
        input.world = {1, 0, 0, 0, 0, 1, 0, 0,
            0, 0, 1, 0, 0, 0, 0, 1};
        input.previous_world = input.world;
        input.bounding_sphere[3] = -1.f;
        input.index_count = static_cast<std::uint32_t>(source.indices.size());
        input.family = xray::render::r5::R5GameplayShaderFamily::Particle;
        const std::uint32_t domain = static_cast<std::uint32_t>(
            source.order.hud ? RenderDomain::Hud : RenderDomain::World);
        input.dynamic_canonical_vertices = source.vertices;
        input.dynamic_indices = source.indices;
        if (source.blend)
        {
            input.flags = domain | xray::render::r5::r5_ordered_draw_flags(
                xray::render::r5::R5OrderedStream::Transparent, *source.blend);
            transparent_draws.push_back({source.order, input});
        }
        if (source.distorts)
        {
            input.flags = domain | xray::render::r5::r5_distortion_flags(
                {}, xray::render::r5::R5TransparentKind::Particle);
            distortion_draws.push_back({source.order, input});
        }
    }
    append_sky_effects();
    for (auto* ordered : {&transparent_draws, &distortion_draws})
    {
        std::ranges::stable_sort(
            *ordered, xray::render::r5::r5_draws_before, &Impl::OrderedDraw::order);
    }
    // When the scene is full, the draws at the back give way.
    const std::size_t dropped = std::min(
        requested_draws.particles - draws.particles, transparent_draws.size());
    for (const Impl::OrderedDraw& draw : std::span(transparent_draws).subspan(dropped))
        gameplay_inputs.push_back(draw.input);
    if (!strstr(Core.Params, "-nodistort") &&
        gameplay_inputs.size() + distortion_draws.size() <= xray::render::r5::R5GameplayMaxDraws)
    {
        for (const Impl::OrderedDraw& draw : distortion_draws)
            gameplay_inputs.push_back(draw.input);
    }
    gameplay_inputs.insert(gameplay_inputs.end(), m_impl->flare_inputs_scratch.begin(),
        m_impl->flare_inputs_scratch.end());
    xray::render::r5::R5GameplaySceneSnapshot& gameplay_scene = m_impl->gameplay_scene_scratch;
    std::string gameplay_diagnostics;
    const bool gameplay_built = xray::render::r5::rebuild_r5_gameplay_scene_snapshot(
        gameplay_inputs, gameplay_scene, gameplay_diagnostics);
    if (gameplay_built && gameplay_scene.omitted_draws != 0 && !m_impl->snapshot_omission_reported)
    {
        m_impl->snapshot_omission_reported = true;
        Msg("! R5 omitted %u gameplay draws; later omissions are not reported: %s",
            gameplay_scene.omitted_draws, gameplay_diagnostics.c_str());
    }
    const bool gameplay_published = gameplay_built && [&]()
    {
        Matrix4x4 identity = {};
        identity.elements[0] = 1.f;
        identity.elements[5] = 1.f;
        identity.elements[10] = 1.f;
        identity.elements[15] = 1.f;
        const Matrix4x4 view_projection =
            to_vulkan_glsl_mvp(identity, m_impl->queued_view, m_impl->queued_projection);
        // Render-graph HLSL is compiled with DXC -Zpr. X-Ray transforms
        // row vectors, while the shader executes matrix * vector, so the
        // frame matrix must be transposed at the upload boundary.
        xray::render::r5::store_r5_gameplay_matrix(view_projection.elements,
            gameplay_scene.frame.view_projection);
        gameplay_scene.frame.previous_view_projection = gameplay_scene.frame.view_projection;
        Fmatrix view_from_camera = m_impl->queued_view;
        view_from_camera.c.set(0.f, 0.f, 0.f);
        const Matrix4x4 hud_view_projection =
            to_vulkan_glsl_mvp(identity, view_from_camera, m_impl->queued_hud_projection);
        xray::render::r5::store_r5_gameplay_matrix(hud_view_projection.elements,
            gameplay_scene.frame.hud_view_projection);
        const Matrix4x4 camera_hud_view_projection =
            to_vulkan_glsl_mvp(identity, view_from_camera, m_impl->queued_camera_projection);
        xray::render::r5::store_r5_gameplay_matrix(camera_hud_view_projection.elements,
            gameplay_scene.frame.camera_hud_view_projection);
        // Fmatrix::invert is affine-only and cannot invert these. A singular
        // projection rasterizes no pixels, so leaving its inverse zeroed is safe.
        xray::render::r5::store_r5_gameplay_inverse_matrix(view_projection.elements,
            gameplay_scene.frame.inverse_view_projection);
        xray::render::r5::store_r5_gameplay_inverse_matrix(hud_view_projection.elements,
            gameplay_scene.frame.inverse_hud_view_projection);
        xray::render::r5::store_r5_gameplay_inverse_matrix(camera_hud_view_projection.elements,
            gameplay_scene.frame.inverse_camera_hud_view_projection);
        gameplay_scene.frame.camera_position = {Device.vCameraPosition.x, Device.vCameraPosition.y,
            Device.vCameraPosition.z, 1.f};
        gameplay_scene.lights.clear();
        gameplay_scene.local_shadows.clear();
        // Objects that appeared, moved, or vanished.
        for (const auto* casters : {&m_impl->rigid_casters, &m_impl->previous_rigid_casters})
        {
            const auto& others = casters == &m_impl->rigid_casters ?
                m_impl->previous_rigid_casters : m_impl->rigid_casters;
            for (const auto& [hash, sphere] : *casters)
            {
                if (!others.contains(hash))
                    m_impl->moving_casters_scratch.push_back(sphere);
            }
        }
        m_impl->shadow_maps = 0;
        m_impl->shadow_maps_drawn = 0;
        // Lights with a shadow map come first, so that culling can stop there.
        for (const bool shadowed : {true, false})
        {
            for (const Impl::LocalLight& local : m_impl->local_lights)
            {
                const auto views = std::span(m_impl->local_light_views)
                    .subspan(local.first_view, local.view_count);
                if (shadowed != std::ranges::any_of(views,
                        [](const Impl::LocalLightView& view) { return view.tile.has_value(); }))
                    continue;
                const xray::render::r5::FrameLight& light = local.light;
                xray::render::r5::R5GpuLightRecord record;
                record.position_and_range = {
                    light.position[0], light.position[1], light.position[2], light.range};
                record.direction_and_cone = {
                    light.direction[0], light.direction[1], light.direction[2], light.cone};
                const float color[4] = {light.color[0] * local.fade,
                    light.color[1] * local.fade, light.color[2] * local.fade, 1.f};
                record.color_and_specular = {
                    color[0], color[1], color[2], r4_diffuse_to_specular(color)};
                record.type = static_cast<std::uint32_t>(light.type);
                record.projected_material = local.projected_material;
                if (!views.empty())
                {
                    record.projection_index =
                        static_cast<std::uint32_t>(gameplay_scene.local_shadows.size());
                }
                for (const Impl::LocalLightView& view : views)
                {
                    const bool redraw = view.tile &&
                        m_impl->shadow_map_cache.redraw(*view.tile, view.projection,
                            std::ranges::any_of(m_impl->moving_casters_scratch,
                                [&view](const std::array<float, 4>& sphere) {
                                    return xray::render::r5::r5_sphere_visible(
                                        view.projection, sphere);
                                }));
                    m_impl->shadow_maps += view.tile ? 1U : 0U;
                    m_impl->shadow_maps_drawn += redraw ? 1U : 0U;
                    gameplay_scene.local_shadows.push_back(
                        xray::render::r5::r5_local_shadow_record(view.projection,
                            view.tile ? &*view.tile : nullptr, redraw));
                }
                gameplay_scene.lights.push_back(record);
            }
            if (shadowed)
            {
                gameplay_scene.frame.renderer_settings1[3] =
                    static_cast<std::uint32_t>(gameplay_scene.local_shadows.size());
            }
        }
        gameplay_scene.frame.renderer_settings0[0] =
            static_cast<std::uint32_t>(gameplay_scene.lights.size());
        gameplay_scene.frame.renderer_settings0[1] =
            ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES) ? 1u : 0u;
        gameplay_scene.frame.renderer_settings0[2] =
            ps_r2_ls_flags.test(R2FLAG_SOFT_WATER) ? 1u : 0u;
        gameplay_scene.frame.renderer_settings1[0] =
            m_impl->device.sampled_image_ready(images.smaa_area) &&
                m_impl->device.sampled_image_ready(images.smaa_search) ? ps_smaa_quality : 0u;
        xray::render::r5::store_r4_corrections({
            .exposure = ps_r2_img_exposure,
            .gamma = ps_r2_img_gamma,
            .saturation = ps_r2_img_saturation,
            .color_grading = {ps_r2_img_cg.x, ps_r2_img_cg.y, ps_r2_img_cg.z},
            .vignette = {ps_vignette_control.x, ps_vignette_control.y, ps_vignette_control.z},
            .film_curve = ps_r2_tnmp_onoff == 1.f,
            .film = {ps_r2_tnmp_a, ps_r2_tnmp_b, ps_r2_tnmp_c, ps_r2_tnmp_d, ps_r2_tnmp_e,
                ps_r2_tnmp_f},
            .film_white = ps_r2_tnmp_w,
            .film_exposure = ps_r2_tnmp_exposure,
            .film_gamma = ps_r2_tnmp_gamma,
            .fast_bloom = ps_r2_ls_flags.test(R2FLAG_FASTBLOOM) != 0,
            .bloom_threshold = ps_r2_ls_bloom_threshold,
            .bloom_kernel = ps_r2_ls_bloom_kernel_g,
            .bloom_scale = ps_r2_ls_bloom_kernel_scale},
            static_cast<float>(std::max<u32>(Device.dwWidth, 1u)) /
                static_cast<float>(std::max<u32>(Device.dwHeight, 1u)),
            gameplay_scene.frame);
        xray::render::r5::R5ScreenEffects effects =
            static_cast<const R5RenderTarget&>(*m_impl->device.render_target()).effects();
        SampledImageInfo noise;
        if (!m_impl->device.sampled_image_ready(images.noise) ||
            !m_impl->device.sampled_image_info(images.noise, noise))
        {
            noise.width = noise.height = 1;
            effects.noise = 0.f;
        }
        if ((effects.color_map_interpolate < 1.f &&
                !m_impl->device.sampled_image_ready(images.color_maps[0])) ||
            (effects.color_map_interpolate > 0.f &&
                !m_impl->device.sampled_image_ready(images.color_maps[1])))
        {
            effects.color_map_influence = 0.f;
        }
        const std::array<std::uint32_t, 2> noise_tile =
            xray::render::r5::r4_noise_tile(effects, noise.width, noise.height);
        const auto noise_shift = m_impl->noise_shift.advance(effects, Device.fTimeDelta, noise_tile,
            [](std::uint32_t count)
            { return static_cast<std::uint32_t>(::Random.randI(static_cast<int>(count))); });
        xray::render::r5::store_r4_screen_effects(effects,
            {std::max<u32>(Device.dwWidth, 1u), std::max<u32>(Device.dwHeight, 1u)},
            noise_tile, noise_shift, gameplay_scene.frame);
        std::copy_n(m_impl->frame_environment.ambient, 3,
            gameplay_scene.frame.forward_ambient_and_water.begin());
        gameplay_scene.frame.forward_ambient_and_water[3] =
            m_impl->frame_environment.water_intensity;
        std::copy_n(m_impl->frame_environment.hemi_color, 3,
            gameplay_scene.frame.forward_hemi.begin());
        std::copy_n(m_impl->frame_environment.sun_color, 3,
            gameplay_scene.frame.forward_sun.begin());
        if (const ShadersExternalData* constants = g_pGamePersistent->m_pGShaderConstants)
        {
            gameplay_scene.frame.forward_hemi[3] = constants->hud_params.x;
            gameplay_scene.frame.forward_sun[3] = constants->hud_params.z;
        }
        gameplay_scene.frame.sun_disc_color = {};
        if (const auto& sun = r5_sky_effects().sun)
        {
            const auto vector = [](const Fvector& value) {
                return std::array{value.x, value.y, value.z};
            };
            gameplay_scene.frame.sun_disc = xray::render::r5::r5_screen_sprite(
                gameplay_scene.frame.view_projection, vector(sun->center),
                vector(sun->right), vector(sun->up));
            gameplay_scene.frame.sun_disc_color = {color_get_R(sun->color) / 255.f,
                color_get_G(sun->color) / 255.f, color_get_B(sun->color) / 255.f,
                gameplay_scene.frame.sun_disc[2] != 0.f ? color_get_A(sun->color) / 255.f : 0.f};
        }
        const float width = static_cast<float>(Device.dwWidth);
        const float height = static_cast<float>(Device.dwHeight);
        gameplay_scene.frame.resolution_and_inverse = {
            width, height, width > 0.f ? 1.f / width : 0.f, height > 0.f ? 1.f / height : 0.f};
        gameplay_scene.frame.time_and_frame = {Device.fTimeGlobal, Device.fTimeDelta,
            static_cast<float>(Device.dwFrame), 0.f};
        std::copy_n(&m_impl->tree_wind.x, 4,
            gameplay_scene.frame.wind_direction_and_strength.begin());
        std::copy_n(&m_impl->tree_wave.x, 4,
            gameplay_scene.frame.vegetation_wave.begin());
        constexpr float minimum_ambient = .001f;
        const float ambient_scale = ps_r2_sun_lumscale_amb +
            g_pGamePersistent->nv_shader_data.lum_factor;
        const float hemisphere_scale = 4.f * ps_r2_sun_lumscale_hemi;
        for (std::size_t component = 0; component != 3; ++component)
        {
            gameplay_scene.frame.environment_ambient[component] = std::max(
                m_impl->frame_environment.ambient[component] * 2.f, minimum_ambient) *
                ambient_scale;
            gameplay_scene.frame.fog_color[component] =
                m_impl->frame_environment.fog_color[component];
            gameplay_scene.frame.environment_hemi[component] =
                m_impl->frame_environment.hemi_color[component] * hemisphere_scale;
            gameplay_scene.frame.sun_color[component] =
                m_impl->frame_environment.sun_color[component] *
                ps_r2_sun_lumscale * ps_r2_sun_lumscale_color[component];
            gameplay_scene.frame.sun_direction[component] =
                m_impl->frame_environment.sun_direction[component];
        }
        gameplay_scene.frame.environment_ambient[3] =
            g_pGamePersistent->pda_shader_data.pda_display_factor;
        gameplay_scene.frame.pda_screen = {
            g_pGamePersistent->pda_shader_data.pda_display_factor,
            g_pGamePersistent->pda_shader_data.pda_psy_influence,
            g_pGamePersistent->pda_shader_data.pda_displaybrightness, 0.f};
        gameplay_scene.frame.sun_shafts = {
            sun_shafts_intensity(m_impl->frame_environment),
            ps_r_sun_shafts == 1 ? 15.f : ps_r_sun_shafts == 2 ? 25.f : 30.f, 0.f, 0.f};
        gameplay_scene.frame.environment_hemi[3] = m_impl->frame_environment.environment_weight;
        const float sun_color[4] = {gameplay_scene.frame.sun_color[0],
            gameplay_scene.frame.sun_color[1], gameplay_scene.frame.sun_color[2]};
        gameplay_scene.frame.sun_color[3] = r4_diffuse_to_specular(sun_color);
        gameplay_scene.frame.sun_direction[3] = 0.f;
        const xray::render::r5::R5SunCascadeInput sun_cascade_input =
            sun_cascade_view(m_impl->frame_environment.sun_direction);
        xray::render::r5::R5SunCascadeSet sun_cascades;
        if (xray::render::r5::build_r5_sun_cascades(sun_cascade_input,
                sun_cascade_settings(m_impl->frame_environment), sun_cascades))
        {
            gameplay_scene.sun_shadow.settings[0] = sun_cascades.valid_mask;
            // r2_R_sun.cpp draws grass while cascade <= ssfx_grass_shadows.x.
            const std::uint32_t grass_cascades = std::min<std::uint32_t>(
                static_cast<std::uint32_t>(ps_ssfx_grass_shadows.x) + 1U,
                xray::render::r5::R5SunCascadeCount);
            gameplay_scene.sun_shadow.settings[1] =
                psDeviceFlags2.test(rsGrassShadow) ? (1U << grass_cascades) - 1U : 0U;
            for (std::size_t cascade_index = 0;
                 cascade_index != xray::render::r5::R5SunCascadeCount;
                 ++cascade_index)
            {
                const auto& cascade = sun_cascades.cascades[cascade_index];
                gameplay_scene.sun_shadow.view_projection[cascade_index] =
                    cascade.view_projection;
                gameplay_scene.sun_shadow.split_distances[cascade_index] =
                    cascade.far_distance;
                gameplay_scene.sun_shadow.inverse_extents[cascade_index] =
                    cascade.inverse_extent;
                gameplay_scene.sun_shadow.transition_widths[cascade_index] =
                    cascade.transition_width;
                gameplay_scene.sun_shadow.depth_bias[cascade_index] =
                    cascade.depth_bias;
                gameplay_scene.sun_shadow.normal_offsets[cascade_index] =
                    cascade.normal_offset;
            }
        }
        else
        {
            gameplay_scene.sun_shadow.settings[0] = 0;
        }
        const float* sky_color = m_impl->frame_environment.sky_color;
        gameplay_scene.frame.sky_color_and_weight =
            xray::render::r5::r4_unswizzled_vertex_color(sky_color[0], sky_color[1],
                sky_color[2], m_impl->frame_environment.environment_weight);
        gameplay_scene.frame.sky_rotation_and_padding[0] =
            m_impl->frame_environment.sky_rotation;
        const float* clouds_color = m_impl->frame_environment.clouds_color;
        gameplay_scene.frame.clouds_color =
            xray::render::r5::r4_unswizzled_vertex_color(clouds_color[0],
                clouds_color[1], clouds_color[2], clouds_color[3]);
        std::copy_n(m_impl->frame_environment.rain_color, 3,
            gameplay_scene.frame.rain_color_and_density.begin());
        gameplay_scene.frame.rain_color_and_density[3] =
            m_impl->frame_environment.rain_density;
        const float rain_wind_direction =
            -m_impl->frame_environment.wind_direction;
        const float rain_gust = std::clamp(
            g_pGamePersistent->Environment().wind_strength_factor, 0.f, 1.f);
        const float rain_wind_strength = std::clamp(
            m_impl->frame_environment.wind_velocity * 0.001f +
                (rain_gust - .5f) * .3f,
            0.f, 1.f);
        gameplay_scene.frame.weather_wind = {
            _sin(rain_wind_direction), _cos(rain_wind_direction),
            rain_wind_strength, rain_gust};
        const float rain_tilt = deg2rad(35.f) *
            gameplay_scene.frame.weather_wind[2];
        Fvector rain_direction;
        rain_direction.set(
            gameplay_scene.frame.weather_wind[0] * _sin(rain_tilt),
            -_cos(rain_tilt),
            gameplay_scene.frame.weather_wind[1] * _sin(rain_tilt));
        rain_direction.normalize_safe();
        constexpr float rain_map_extent = 64.f;
        constexpr float rain_map_resolution = 512.f;
        constexpr float rain_map_texel = rain_map_extent / rain_map_resolution;
        Fvector rain_center;
        rain_center.mad(Device.vCameraPosition, Device.vCameraDirection, 5.f);
        Fvector rain_right;
        rain_right.crossproduct(Fvector{0.f, 1.f, 0.f}, rain_direction);
        if (rain_right.square_magnitude() < EPS_S)
            rain_right.set(1.f, 0.f, 0.f);
        else
            rain_right.normalize();
        Fvector rain_map_up;
        rain_map_up.crossproduct(rain_direction, rain_right).normalize_safe();
        const float rain_depth_coordinate = rain_center.dotproduct(rain_direction);
        const float snapped_right = std::floor(
            rain_center.dotproduct(rain_right) / rain_map_texel) * rain_map_texel;
        const float snapped_up = std::floor(
            rain_center.dotproduct(rain_map_up) / rain_map_texel) * rain_map_texel;
        rain_center.mul(rain_direction, rain_depth_coordinate);
        rain_center.mad(rain_center, rain_right, snapped_right);
        rain_center.mad(rain_center, rain_map_up, snapped_up);
        Fvector rain_position;
        rain_position.mad(rain_center, rain_direction, -64.f);
        Fvector rain_up = {0.f, 1.f, 0.f};
        if (_abs(rain_up.dotproduct(rain_direction)) > .99f)
            rain_up.set(0.f, 0.f, 1.f);
        Fmatrix rain_view;
        rain_view.build_camera_dir(rain_position, rain_direction, rain_up);
        Fmatrix rain_projection;
        rain_projection.build_projection_ortho(
            rain_map_extent, rain_map_extent, .1f, 128.f);
        const Matrix4x4 rain_view_projection =
            to_vulkan_glsl_mvp(identity, rain_view, rain_projection);
        xray::render::r5::store_r5_gameplay_matrix(
            rain_view_projection.elements,
            gameplay_scene.frame.rain_view_projection);
        Fmatrix inverse_rain_view_projection;
        inverse_rain_view_projection.invert(
            restore_matrix(rain_view_projection));
        const Matrix4x4 inverse_rain_snapshot =
            snapshot_matrix(inverse_rain_view_projection);
        xray::render::r5::store_r5_gameplay_matrix(
            inverse_rain_snapshot.elements,
            gameplay_scene.frame.inverse_rain_view_projection);
        gameplay_scene.frame.rain_map_origin_and_extent = {
            rain_center.x, rain_center.y, rain_center.z, rain_map_extent};
        gameplay_scene.frame.rain_direction_and_bias = {
            rain_direction.x, rain_direction.y, rain_direction.z, .0015f};
        gameplay_scene.frame.rain_simulation[0] =
            static_cast<std::uint32_t>(m_impl->level_generation);
        gameplay_scene.frame.rain_simulation[1] =
            static_cast<std::uint32_t>(gameplay_scene.draws.size());
        gameplay_scene.frame.rain_simulation[2] =
            valid_handle_value(m_impl->rain_splash_mesh) ?
                m_impl->rain_splash_mesh.slot :
                xray::render::r5::R5GameplayInvalidIndex;
        gameplay_scene.frame.rain_simulation[3] =
            m_impl->rain_splash_index_count;
        // Both textures stream in.
        const bool wet = ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF) &&
            m_impl->frame_environment.rain_density >= EPS_L &&
            m_impl->device.sampled_image_ready(images.water_splashes) &&
            m_impl->device.sampled_image_ready(images.water_flow);
        const Fvector& eye = Device.vCameraPosition;
        const Fvector& look = Device.vCameraDirection;
        xray::render::r5::store_r4_wet_surfaces({
            .rain_density = wet ? m_impl->frame_environment.rain_density : 0.f,
            .camera_position = {eye.x, eye.y, eye.z},
            .camera_direction = {look.x, look.y, look.z},
            .field_of_view = deg2rad(Device.fFOV),
            .aspect = static_cast<float>(std::max<u32>(Device.dwWidth, 1u)) /
                static_cast<float>(std::max<u32>(Device.dwHeight, 1u)),
            .far_distance = ps_r3_dyn_wet_surf_far,
            // R4 cannot use more than its shadow map has.
            .map_size = static_cast<std::uint32_t>(std::min(ps_r3_dyn_wet_surf_sm_res, 2048)),
        }, gameplay_scene.frame);
        gameplay_scene.frame.display_parameters = m_impl->exposure_feedback.advance({
            .middle_gray = ps_r2_tonemap_middlegray,
            .low_luminance = ps_r2_tonemap_low_lum,
            .amount = ps_r2_ls_flags.test(R2FLAG_TONEMAP) ? ps_r2_tonemap_amount : 0.f,
            .adaptation = ps_r2_tonemap_adaptation,
        }, Device.fTimeDelta);
        gameplay_scene.frame.fog_parameters = {
            m_impl->frame_environment.fog_near, m_impl->frame_environment.fog_far,
            m_impl->frame_environment.fog_density, m_impl->frame_environment.far_plane};
        return m_impl->device.publish_gameplay_scene(
            gameplay_scene, m_impl->frame_environment_images);
    }();
    if (!gameplay_published)
    {
        if (!m_impl->snapshot_failure_reported)
        {
            m_impl->snapshot_failure_reported = true;
            Msg("! R5 graph gameplay snapshot failed; presenting a cleared frame: %s",
                gameplay_built ? "publication rejected" : gameplay_diagnostics.c_str());
        }
        const bool frame_aborted = m_impl->device.abort_frame();
        const bool discarded = consume_world_queue();
        R_ASSERT2(frame_aborted, "R5 gameplay snapshot frame abort failed");
        R_ASSERT2(discarded, "R5 gameplay snapshot queue discard failed");
        return;
    }
    m_impl->snapshot_failure_reported = false;
    R_ASSERT2(consume_world_queue(), "R5 graph-owned gameplay queue consume failed");
    return;

    const auto projection_for = [this](RenderDomain domain) -> const Fmatrix&
    {
        if (domain == RenderDomain::Hud)
            return m_impl->queued_hud_projection;
        if (domain == RenderDomain::CameraAttachedHud)
            return m_impl->queued_camera_projection;
        return m_impl->queued_projection;
    };
    const auto dynamic_draw = [&](std::size_t index, const Matrix4x4& mvp)
    {
        const WorldSubmission& submission = m_impl->world_queue[index];
        const auto& geometry = m_impl->world_queue_dynamic[index];
        if (submission.draw_kind == WorldDrawKind::SampledOpaque)
        {
            return xray::render::r5::make_dynamic_indexed_draw(
                geometry.sampled_vertices.data(), geometry.sampled_vertices.size(),
                geometry.indices.data(), geometry.indices.size(), mvp, submission.pipeline,
                submission.material, submission.domain);
        }
        return xray::render::r5::make_dynamic_indexed_draw(
            geometry.color_vertices.data(), geometry.color_vertices.size(), geometry.indices.data(),
            geometry.indices.size(), mvp, submission.pipeline, submission.domain);
    };

    bool recorded = true;
    for (std::size_t index = 0; recorded && index < m_impl->world_queue_size; ++index)
    {
        const WorldSubmission& submission = m_impl->world_queue[index];
        if (submission.flags == WorldSubmissionFlags::None)
            continue;
        if (submission.flags == WorldSubmissionFlags::DeferredStaticLmh)
        {
            const DeferredStaticLmhDraw draw = {
                submission.deferred_mesh, submission.material, submission.deferred_slice,
                deferred_static_transforms(submission.model, m_impl->queued_view,
                    m_impl->queued_projection)};
            recorded = m_impl->device.record_deferred_static_lmh_draw(draw);
            if (!recorded)
                Msg("! R5 deferred-static-lmh recording failed: index=%u indices=%u",
                    static_cast<u32>(index), submission.deferred_slice.index_count);
            continue;
        }
        if (submission.flags == WorldSubmissionFlags::DeferredDynamic)
        {
            const Impl::DynamicWorldGeometry& geometry = m_impl->world_queue_dynamic[index];
            const DeferredDynamicDraw draw = {
                geometry.deferred_vertices.data(),
                geometry.deferred_vertices.size(),
                geometry.indices.data(),
                geometry.indices.size(),
                submission.material,
                deferred_static_transforms(submission.model, m_impl->queued_view,
                    m_impl->queued_projection),
            };
            recorded = m_impl->device.record_deferred_dynamic_draw(draw);
            if (!recorded)
                Msg("! R5 deferred-dynamic recording failed: index=%u indices=%u",
                    static_cast<u32>(index), submission.index_count);
            continue;
        }
        if (submission.flags == WorldSubmissionFlags::Tree)
        {
            const Impl::TreeWorldSubmission& source = m_impl->world_queue_tree[index];
            Matrix4x4 identity = {};
            identity.elements[0] = 1.f;
            identity.elements[5] = 1.f;
            identity.elements[10] = 1.f;
            identity.elements[15] = 1.f;
            const TreeDraw draw = {
                submission.mesh,
                submission.material,
                source.slice,
                deferred_static_transforms(identity, m_impl->queued_view,
                    m_impl->queued_projection),
                tree_static_globals(m_impl->queued_view, m_impl->queued_projection,
                    m_impl->frame_environment),
                tree_constants(source.transform, source.color_scale, source.color_bias,
                    m_impl->queued_view, m_impl->tree_wind, m_impl->tree_wave),
            };
            recorded = m_impl->device.record_tree_draw(draw);
            if (!recorded)
                Msg("! R5 tree recording failed: index=%u indices=%u", static_cast<u32>(index),
                    source.slice.index_count);
        }
    }
    const R4StaticGlobalsBlock lod_static_globals = tree_static_globals(
        m_impl->queued_view, m_impl->queued_projection, m_impl->frame_environment);
    for (std::size_t index = 0; recorded && index < m_impl->world_queue_lods.size(); ++index)
    {
        const Impl::LodWorldSubmission& source = m_impl->world_queue_lods[index];
        if (!source.material)
        {
            recorded = false;
            break;
        }
        const LodDraw draw = {
            source.vertices,
            source.material->handle(),
            lod_static_globals,
        };
        recorded = m_impl->device.record_lod_draw(draw);
        if (!recorded)
            Msg("! R5 LOD recording failed: index=%u", static_cast<u32>(index));
    }
    std::unordered_map<std::uint64_t, xray::render::r5::SpotShadowTile> rendered_shadow_tiles;
    std::uint32_t rendered_shadow_pages = 0;
    std::size_t rendered_shadow_casters = 0;
    Fmatrix sun_shadow_view;
    Fmatrix sun_shadow_projection;
    sun_shadow_view_projection(m_impl->frame_environment, sun_shadow_view, sun_shadow_projection);
    const auto shadow_caster_sphere =
        [this](std::size_t index, Fvector& center, float& radius) noexcept
    {
        if (index >= m_impl->world_queue_size)
            return false;
        const WorldSubmission& submission = m_impl->world_queue[index];
        if (submission.domain != RenderDomain::World)
        {
            return false;
        }
        if (submission.flags == WorldSubmissionFlags::Tree)
        {
            const Impl::TreeWorldSubmission& tree = m_impl->world_queue_tree[index];
            center = tree.sphere_center;
            radius = tree.sphere_radius;
            return _valid(radius) && radius >= 0.f;
        }
        if (submission.flags != WorldSubmissionFlags::DeferredStaticLmh)
            return false;
        const auto& geometry = m_impl->world_queue_geometry[index];
        if (!geometry)
            return false;
        const auto& bounds = geometry->bounds();
        center.set(bounds.sphere_center[0], bounds.sphere_center[1], bounds.sphere_center[2]);
        const Fmatrix world = restore_matrix(submission.model);
        world.transform_tiny(center);
        const float scale =
            std::max({world.i.magnitude(), world.j.magnitude(), world.k.magnitude()});
        radius = bounds.sphere_radius * scale;
        return _valid(radius) && radius >= 0.f;
    };
    const auto shadow_overlap_count =
        [this, &shadow_caster_sphere](const xray::render::r5::FrameLight& light) noexcept
    {
        Fmatrix light_view;
        Fmatrix light_projection;
        spot_light_view_projection(light, light_view, light_projection);
        Fmatrix light_transform;
        light_transform.mul(light_projection, light_view);
        CFrustum light_frustum;
        light_frustum.CreateFromMatrix(light_transform, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
        std::size_t count = 0;
        for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
        {
            Fvector center;
            float radius = 0.f;
            if (shadow_caster_sphere(index, center, radius) &&
                light_frustum.testSphere_dirty(center, radius))
            {
                ++count;
            }
        }
        return count;
    };
    std::vector<xray::render::r5::SpotShadowTileRequest> shadow_requests;
    std::unordered_map<std::uint64_t, const xray::render::r5::FrameLight*> shadow_candidates;
    if (recorded)
    {
        for (const xray::render::r5::FrameLight& light : m_impl->frame_lights.lights())
        {
            if (light.identity == 0 || light.type != xray::render::r5::FrameLightType::Spot ||
                !light.shadow || light.hud || shadow_overlap_count(light) == 0)
            {
                continue;
            }
            const auto cached = m_impl->spot_shadow_cached_sizes.try_emplace(
                light.identity, xray::render::r5::R5SpotShadowInitialSize);
            const xray::render::r5::SpotShadowSizeSettings settings = {
                ps_r2_ls_squality,
                static_cast<std::uint32_t>(std::max(ps_ssfx_shadows.x, 5.f)),
                static_cast<std::uint32_t>(
                    std::min(ps_ssfx_shadows.y,
                        static_cast<float>(xray::render::r5::R5SpotShadowAtlasExtent))),
            };
            cached.first->second =
                xray::render::r5::r4_spot_shadow_size(
                    light, &Device.vCameraPosition.x, settings, cached.first->second);
            shadow_requests.push_back({light.identity, cached.first->second});
            shadow_candidates.emplace(light.identity, &light);
        }
    }
    std::vector<xray::render::r5::SpotShadowTile> shadow_tiles;
    if (recorded && !shadow_requests.empty() &&
        !xray::render::r5::pack_r4_spot_shadow_tiles(shadow_requests, shadow_tiles,
            rendered_shadow_pages))
    {
        recorded = false;
        Msg("! R5 local spot shadow atlas packing failed: lights=%u",
            static_cast<u32>(shadow_requests.size()));
    }
    m_impl->spot_shadow_casters.clear();
    m_impl->spot_shadow_static_casters.clear();
    m_impl->spot_shadow_tree_casters.clear();
    m_impl->spot_shadow_lights.clear();
    if (recorded)
    {
        Fmatrix sun_transform;
        sun_transform.mul(sun_shadow_projection, sun_shadow_view);
        CFrustum sun_frustum;
        sun_frustum.CreateFromMatrix(sun_transform, FRUSTUM_P_ALL);
        const std::size_t model_first = m_impl->spot_shadow_casters.size();
        const std::size_t static_first = m_impl->spot_shadow_static_casters.size();
        const std::size_t tree_first = m_impl->spot_shadow_tree_casters.size();
        for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
        {
            Fvector center;
            float radius = 0.f;
            if (!shadow_caster_sphere(index, center, radius) ||
                !sun_frustum.testSphere_dirty(center, radius))
            {
                continue;
            }
            const WorldSubmission& submission = m_impl->world_queue[index];
            if (submission.flags == WorldSubmissionFlags::DeferredStaticLmh)
            {
                m_impl->spot_shadow_static_casters.push_back({
                    submission.deferred_mesh,
                    submission.material,
                    submission.deferred_slice,
                    deferred_static_transforms(submission.model, sun_shadow_view,
                        sun_shadow_projection),
                });
                continue;
            }
            if (submission.flags == WorldSubmissionFlags::Tree)
            {
                const Impl::TreeWorldSubmission& source = m_impl->world_queue_tree[index];
                Matrix4x4 identity = {};
                identity.elements[0] = 1.f;
                identity.elements[5] = 1.f;
                identity.elements[10] = 1.f;
                identity.elements[15] = 1.f;
                m_impl->spot_shadow_tree_casters.push_back({
                    submission.mesh,
                    submission.material,
                    source.slice,
                    deferred_static_transforms(identity, sun_shadow_view, sun_shadow_projection),
                    tree_constants(source.transform, source.color_scale, source.color_bias,
                        sun_shadow_view, m_impl->tree_wind, m_impl->tree_wave),
                });
                continue;
            }
            if (submission.flags != WorldSubmissionFlags::DeferredDynamic)
            {
                continue;
            }
            const Impl::DynamicWorldGeometry& geometry = m_impl->world_queue_dynamic[index];
            if (geometry.deferred_vertices.empty() || geometry.indices.empty())
            {
                continue;
            }
            m_impl->spot_shadow_casters.push_back({
                geometry.deferred_vertices.data(),
                geometry.deferred_vertices.size(),
                geometry.indices.data(),
                geometry.indices.size(),
                submission.material,
                deferred_static_transforms(submission.model, sun_shadow_view,
                    sun_shadow_projection),
            });
        }
        const std::size_t model_count = m_impl->spot_shadow_casters.size() - model_first;
        const std::size_t static_count = m_impl->spot_shadow_static_casters.size() - static_first;
        const std::size_t tree_count = m_impl->spot_shadow_tree_casters.size() - tree_first;
        if (model_count != 0 || static_count != 0 || tree_count != 0)
        {
            m_impl->spot_shadow_lights.push_back({
                0,
                0,
                0,
                xray::render::r5::R5SpotShadowAtlasExtent,
                tree_static_globals(sun_shadow_view, sun_shadow_projection,
                    m_impl->frame_environment),
                model_first,
                model_count,
                static_first,
                static_count,
                tree_first,
                tree_count,
            });
            rendered_shadow_casters += model_count + static_count + tree_count;
        }
    }
    for (const xray::render::r5::SpotShadowTile& tile : shadow_tiles)
    {
        const auto candidate = shadow_candidates.find(tile.light_identity);
        if (candidate == shadow_candidates.end())
        {
            recorded = false;
            break;
        }
        const xray::render::r5::FrameLight& light = *candidate->second;
        Fmatrix light_view;
        Fmatrix light_projection;
        spot_light_view_projection(light, light_view, light_projection);
        Fmatrix light_transform;
        light_transform.mul(light_projection, light_view);
        CFrustum light_frustum;
        light_frustum.CreateFromMatrix(light_transform, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
        const std::size_t model_first = m_impl->spot_shadow_casters.size();
        const std::size_t static_first = m_impl->spot_shadow_static_casters.size();
        const std::size_t tree_first = m_impl->spot_shadow_tree_casters.size();
        for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
        {
            const WorldSubmission& submission = m_impl->world_queue[index];
            if (submission.flags == WorldSubmissionFlags::DeferredStaticLmh &&
                submission.domain == RenderDomain::World)
            {
                Fvector center;
                float radius = 0.f;
                if (!shadow_caster_sphere(index, center, radius) ||
                    !light_frustum.testSphere_dirty(center, radius))
                {
                    continue;
                }
                m_impl->spot_shadow_static_casters.push_back({
                    submission.deferred_mesh,
                    submission.material,
                    submission.deferred_slice,
                    deferred_static_transforms(submission.model, light_view, light_projection),
                });
                continue;
            }
            if (submission.flags == WorldSubmissionFlags::Tree &&
                submission.domain == RenderDomain::World)
            {
                Fvector center;
                float radius = 0.f;
                if (!shadow_caster_sphere(index, center, radius) ||
                    !light_frustum.testSphere_dirty(center, radius))
                {
                    continue;
                }
                const Impl::TreeWorldSubmission& source = m_impl->world_queue_tree[index];
                Matrix4x4 identity = {};
                identity.elements[0] = 1.f;
                identity.elements[5] = 1.f;
                identity.elements[10] = 1.f;
                identity.elements[15] = 1.f;
                m_impl->spot_shadow_tree_casters.push_back({
                    submission.mesh,
                    submission.material,
                    source.slice,
                    deferred_static_transforms(identity, light_view, light_projection),
                    tree_constants(source.transform, source.color_scale, source.color_bias,
                        light_view, m_impl->tree_wind, m_impl->tree_wave),
                });
                continue;
            }
            if (submission.flags != WorldSubmissionFlags::DeferredDynamic ||
                submission.domain != RenderDomain::World)
            {
                continue;
            }
            const Impl::DynamicWorldGeometry& geometry = m_impl->world_queue_dynamic[index];
            if (geometry.deferred_vertices.empty() || geometry.indices.empty())
            {
                continue;
            }
            m_impl->spot_shadow_casters.push_back({
                geometry.deferred_vertices.data(),
                geometry.deferred_vertices.size(),
                geometry.indices.data(),
                geometry.indices.size(),
                submission.material,
                deferred_static_transforms(submission.model, light_view, light_projection),
            });
        }
        const std::size_t model_count = m_impl->spot_shadow_casters.size() - model_first;
        const std::size_t static_count = m_impl->spot_shadow_static_casters.size() - static_first;
        const std::size_t tree_count = m_impl->spot_shadow_tree_casters.size() - tree_first;
        if (model_count != 0 || static_count != 0 || tree_count != 0)
        {
            xray::render::r5::SpotShadowTile adjusted_tile = tile;
            ++adjusted_tile.page;
            m_impl->spot_shadow_lights.push_back({
                adjusted_tile.page,
                adjusted_tile.x,
                adjusted_tile.y,
                adjusted_tile.size,
                tree_static_globals(light_view, light_projection, m_impl->frame_environment),
                model_first,
                model_count,
                static_first,
                static_count,
                tree_first,
                tree_count,
            });
            rendered_shadow_tiles.emplace(adjusted_tile.light_identity, adjusted_tile);
            rendered_shadow_casters += model_count + static_count + tree_count;
        }
    }
    const std::size_t tree_submission_count = static_cast<std::size_t>(std::count_if(
        m_impl->world_queue.begin(), m_impl->world_queue.begin() + m_impl->world_queue_size,
        [](const WorldSubmission& submission)
        {
            return submission.domain == RenderDomain::World &&
                   submission.flags == WorldSubmissionFlags::Tree;
        }));
    static std::size_t reported_tree_caster_count = std::numeric_limits<std::size_t>::max();
    if (m_impl->spot_shadow_tree_casters.size() != reported_tree_caster_count)
    {
        Msg("* R5 local shadow tree collection: submissions=%u casters=%u",
            static_cast<u32>(tree_submission_count),
            static_cast<u32>(m_impl->spot_shadow_tree_casters.size()));
        reported_tree_caster_count = m_impl->spot_shadow_tree_casters.size();
    }
    if (recorded && !m_impl->spot_shadow_lights.empty())
    {
        const SpotShadowPass shadow_pass = {
            m_impl->spot_shadow_casters.data(),
            m_impl->spot_shadow_casters.size(),
            m_impl->spot_shadow_static_casters.data(),
            m_impl->spot_shadow_static_casters.size(),
            m_impl->spot_shadow_tree_casters.data(),
            m_impl->spot_shadow_tree_casters.size(),
            m_impl->spot_shadow_lights.data(),
            m_impl->spot_shadow_lights.size(),
            rendered_shadow_pages + 1,
        };
        recorded = m_impl->device.render_spot_shadow(shadow_pass);
        if (!recorded)
            Msg("! R5 local spot shadow recording failed: lights=%u pages=%u "
                "casters=%u",
                static_cast<u32>(m_impl->spot_shadow_lights.size()), rendered_shadow_pages + 1,
                static_cast<u32>(rendered_shadow_casters));
    }
    if (recorded)
        recorded = m_impl->device.begin_lighting_subpass();
    std::size_t recorded_point_lights = 0;
    std::size_t recorded_spot_lights = 0;
    std::size_t recorded_emissive_draws = 0;
    std::size_t skipped_lights = 0;
    bool recorded_sun = false;
    const R4StaticGlobalsBlock light_static_globals = tree_static_globals(
        m_impl->queued_view, m_impl->queued_projection, m_impl->frame_environment);
    const float sun_energy = m_impl->frame_environment.sun_color[0] +
                             m_impl->frame_environment.sun_color[1] +
                             m_impl->frame_environment.sun_color[2];
    if (recorded && sun_energy > EPS_S)
    {
        Fmatrix inverse_view;
        inverse_view.invert(m_impl->queued_view);
        const SunLightDraw draw = {
            sun_transforms(),
            light_static_globals,
            sun_vertex_globals(),
            sun_light_globals(sun_shadow_view, sun_shadow_projection, inverse_view),
            sun_dynamic_light(m_impl->frame_environment, m_impl->queued_view),
        };
        recorded = m_impl->device.record_sun_light(draw);
        recorded_sun = recorded;
    }
    for (RenderDomain domain :
        {RenderDomain::World, RenderDomain::Hud, RenderDomain::CameraAttachedHud})
    {
        for (std::size_t index = 0; recorded && index < m_impl->world_queue_size; ++index)
        {
            const WorldSubmission& submission = m_impl->world_queue[index];
            if (submission.flags != WorldSubmissionFlags::DeferredDynamic ||
                submission.domain != domain)
            {
                continue;
            }
            const auto& material = m_impl->world_queue_material[index];
            if (!material || material->registry_index() >= m_impl->materials.size())
            {
                continue;
            }
            const Impl::MaterialEntry& material_entry =
                m_impl->materials[material->registry_index()];
            R4EmissiveRecipe emissive_recipe;
            if (material_entry.record.get() != material.get() ||
                !r4_emissive_recipe(material_entry.shader_identity, emissive_recipe))
            {
                continue;
            }
            const Impl::DynamicWorldGeometry& source = m_impl->world_queue_dynamic[index];
            if (source.deferred_vertices.empty() || source.indices.empty())
            {
                recorded = false;
                break;
            }
            EmissiveDraw draw = {
                source.deferred_vertices.data(),
                source.deferred_vertices.size(),
                source.indices.data(),
                source.indices.size(),
                deferred_static_transforms(submission.model, m_impl->queued_view,
                    projection_for(domain)),
                {},
                emissive_recipe,
                domain,
            };
            if (g_pGamePersistent)
            {
                draw.pda_params[0] = g_pGamePersistent->pda_shader_data.pda_display_factor;
                draw.pda_params[1] = g_pGamePersistent->pda_shader_data.pda_psy_influence;
                draw.pda_params[2] = g_pGamePersistent->pda_shader_data.pda_displaybrightness;
            }
            recorded = m_impl->device.record_emissive(draw);
            if (recorded)
                ++recorded_emissive_draws;
        }
    }
    for (const xray::render::r5::FrameLight& light : m_impl->frame_lights.lights())
    {
        xray::render::r5::FrameLight hud_light;
        const xray::render::r5::FrameLight* render_light = &light;
        if (light.hud)
        {
            hud_light = light;
            Fvector position = {
                hud_light.position[0],
                hud_light.position[1],
                hud_light.position[2],
            };
            Fvector direction = {
                hud_light.direction[0],
                hud_light.direction[1],
                hud_light.direction[2],
            };
            Device.hud_to_world(position);
            Device.hud_to_world_dir(direction);
            std::copy_n(&position.x, 3, hud_light.position);
            std::copy_n(&direction.x, 3, hud_light.direction);
            render_light = &hud_light;
        }
        const bool point = render_light->type == xray::render::r5::FrameLightType::Point;
        const bool reflected = render_light->type == xray::render::r5::FrameLightType::Reflected;
        const bool spot = render_light->type == xray::render::r5::FrameLightType::Spot;
        if (!point && !reflected && !spot)
        {
            ++skipped_lights;
            continue;
        }
        if (spot)
        {
            if (!recorded || !valid_handle_value(m_impl->light_cone_mesh))
            {
                recorded = false;
                break;
            }
            const Fmatrix model = spot_light_model(*render_light);
            const Matrix4x4 model_snapshot = snapshot_matrix(model);
            Fmatrix inverse_view;
            inverse_view.invert(m_impl->queued_view);
            const auto shadow_tile = rendered_shadow_tiles.find(light.identity);
            const xray::render::r5::SpotShadowTile* tile =
                shadow_tile != rendered_shadow_tiles.end() ? &shadow_tile->second : nullptr;
            const SpotLightDraw draw = {
                m_impl->light_cone_mesh,
                m_impl->light_cone_slice,
                deferred_static_transforms(model_snapshot, m_impl->queued_view,
                    m_impl->queued_projection),
                light_static_globals,
                light_volume_globals(model_snapshot, m_impl->queued_view,
                    m_impl->queued_projection),
                spot_light_globals(*render_light, inverse_view, tile),
                dynamic_light(*render_light, m_impl->queued_view),
                tile ? tile->page : std::numeric_limits<std::uint32_t>::max(),
            };
            recorded = m_impl->device.record_spot_light(draw);
            if (recorded)
                ++recorded_spot_lights;
            continue;
        }
        if (!recorded || !valid_handle_value(m_impl->light_sphere_mesh))
        {
            recorded = false;
            break;
        }
        const Fmatrix model = point_light_model(*render_light);
        const Matrix4x4 model_snapshot = snapshot_matrix(model);
        const PointLightDraw draw = {
            m_impl->light_sphere_mesh,
            m_impl->light_sphere_slice,
            deferred_static_transforms(model_snapshot, m_impl->queued_view,
                m_impl->queued_projection),
            light_static_globals,
            light_volume_globals(model_snapshot, m_impl->queued_view, m_impl->queued_projection),
            dynamic_light(*render_light, m_impl->queued_view),
            reflected,
        };
        recorded = m_impl->device.record_point_light(draw);
        if (recorded)
            ++recorded_point_lights;
    }
    if (!m_impl->light_accumulation_reported)
    {
        Msg("* R5 FP16 lighting accumulation: sun=%u point=%zu spot=%zu "
            "emissive=%zu skipped=%zu shadowed_spot=%zu "
            "shadow_pages=%u shadow_casters=%zu unsupported_shadowed=%zu",
            recorded_sun ? 1u : 0u, recorded_point_lights, recorded_spot_lights,
            recorded_emissive_draws, skipped_lights, rendered_shadow_tiles.size(),
            rendered_shadow_pages, rendered_shadow_casters,
            m_impl->frame_lights.shadowed_count() - rendered_shadow_tiles.size());
        FlushLog();
        m_impl->light_accumulation_reported = true;
    }
    if (recorded)
    {
        const CombineDraw combine = {
            light_static_globals,
            combine_globals(m_impl->frame_environment),
            post_combine_globals(),
            {
                m_impl->frame_environment_textures[0],
                m_impl->frame_environment_textures[1],
            },
            Device.fTimeDelta,
            ps_r2_tonemap_middlegray,
            ps_r2_tonemap_adaptation,
            ps_r2_tonemap_low_lum,
            ps_r2_ls_flags.test(R2FLAG_TONEMAP) ? ps_r2_tonemap_amount : 0.f,
        };
        recorded = m_impl->device.begin_forward_subpass(&combine);
    }
    if (!recorded)
        Msg("! R5 world queue forward-subpass transition failed");
    for (RenderDomain domain :
        {RenderDomain::World, RenderDomain::Hud, RenderDomain::CameraAttachedHud})
    {
        for (std::size_t index = 0; recorded && index < m_impl->world_queue_size; ++index)
        {
            const WorldSubmission& submission = m_impl->world_queue[index];
            if (submission.flags != WorldSubmissionFlags::None)
                continue;
            if (submission.domain != domain)
                continue;
            const Matrix4x4 mvp =
                to_vulkan_glsl_mvp(submission.model, m_impl->queued_view, projection_for(domain));
            if (m_impl->world_queue_is_dynamic[index])
            {
                const DynamicIndexedDraw draw = dynamic_draw(index, mvp);
                const auto packet_validation = validate_dynamic_indexed_draw(draw);
                recorded = m_impl->device.validate_dynamic_indexed_draw(draw);
                if (!recorded)
                    Msg("! R5 world queue validation failed: index=%u domain=%u "
                        "dynamic=1 "
                        "indices=%u packet=%u",
                        static_cast<u32>(index), static_cast<u32>(domain), submission.index_count,
                        static_cast<u32>(packet_validation));
            }
            else
            {
                const IndexedDraw draw = {submission.mesh, mvp,
                    submission.first_index, submission.index_count,
                    submission.vertex_offset, submission.pipeline,
                    submission.draw_kind, submission.topology,
                    submission.material, submission.domain};
                recorded = m_impl->device.validate_indexed_draw(draw);
                if (!recorded)
                    Msg("! R5 world queue validation failed: index=%u domain=%u "
                        "dynamic=0 indices=%u kind=%u",
                        static_cast<u32>(index), static_cast<u32>(domain), submission.index_count,
                        static_cast<u32>(submission.draw_kind));
            }
        }
    }
    for (RenderDomain domain :
        {RenderDomain::World, RenderDomain::Hud, RenderDomain::CameraAttachedHud})
    {
        for (std::size_t index = 0; recorded && index < m_impl->world_queue_size; ++index)
        {
            const WorldSubmission& submission = m_impl->world_queue[index];
            if (submission.flags != WorldSubmissionFlags::None)
                continue;
            if (submission.domain != domain)
                continue;
            const Matrix4x4 mvp =
                to_vulkan_glsl_mvp(submission.model, m_impl->queued_view, projection_for(domain));
            if (m_impl->world_queue_is_dynamic[index])
            {
                recorded = m_impl->device.record_dynamic_indexed_draw(dynamic_draw(index, mvp));
                if (!recorded)
                    Msg("! R5 world queue recording failed: index=%u domain=%u dynamic=1 "
                        "indices=%u",
                        static_cast<u32>(index), static_cast<u32>(domain), submission.index_count);
            }
            else
            {
                const IndexedDraw draw = {submission.mesh, mvp,
                    submission.first_index, submission.index_count,
                    submission.vertex_offset, submission.pipeline,
                    submission.draw_kind, submission.topology,
                    submission.material, submission.domain};
                recorded = m_impl->device.record_indexed_draw(draw);
                if (!recorded)
                    Msg("! R5 world queue recording failed: index=%u domain=%u dynamic=0 "
                        "indices=%u kind=%u",
                        static_cast<u32>(index), static_cast<u32>(domain), submission.index_count,
                        static_cast<u32>(submission.draw_kind));
            }
        }
    }
    const bool depth_restored = m_impl->device.restore_world_depth_range();
    if (!depth_restored)
        Msg("! R5 world queue depth-range restore failed");
    recorded = recorded && depth_restored;

    if (!recorded)
    {
        const bool frame_aborted = m_impl->device.abort_frame();
        const bool discarded = consume_world_queue();
        R_ASSERT2(frame_aborted, "R5 failed frame abort failed");
        R_ASSERT2(discarded, "R5 failed world queue discard failed");
        R_ASSERT2(recorded, "R5 world queue recording failed");
        return;
    }
    R_ASSERT2(consume_world_queue(), "R5 world queue consume failed");
}

void R5RenderInterface::Screenshot(ScreenshotMode mode, LPCSTR name)
{
    ScreenshotImpl(mode, name, nullptr);
}
void R5RenderInterface::Screenshot(ScreenshotMode mode, CMemoryWriter& writer)
{
    ScreenshotImpl(mode, nullptr, &writer);
}
void R5RenderInterface::ScreenshotAsyncBegin()
{
    unsupported("ScreenshotAsyncBegin");
}
void R5RenderInterface::ScreenshotAsyncEnd(CMemoryWriter&)
{
    unsupported("ScreenshotAsyncEnd");
}
void R5RenderInterface::rmNear()
{
}
void R5RenderInterface::rmFar()
{
}
void R5RenderInterface::rmNormal()
{
}
u32 R5RenderInterface::memory_usage()
{
    return 0;
}
u32 R5RenderInterface::active_phase()
{
    // PHASE_SMAP and PHASE_NORMAL of R4.
    return m_impl->shadow_phase ? 1 : 0;
}
bool R5RenderInterface::FrameStatistics(CGameFont* font)
{
    using namespace xray::render::r5;

    if (!font)
        return true;

    const FrameStatisticsSnapshot* statistics = m_impl->device.frame_statistics();
    if (!statistics || statistics->completed_frames == 0)
    {
        font->OutNext("R5 timings: pending");
        return true;
    }

    const auto cpu = [statistics](FrameProfileStage stage)
    {
        const FrameStatisticsMetric& metric =
            statistics->cpu[static_cast<std::size_t>(stage)];
        return metric.available ? metric.milliseconds : 0.0;
    };
    const double waits = cpu(FrameProfileStage::FrameFenceWait) +
        cpu(FrameProfileStage::PresentFenceWait) +
        cpu(FrameProfileStage::ImageFenceWait);
    const double commands = cpu(FrameProfileStage::CommandBufferBegin) +
        cpu(FrameProfileStage::CommandBufferEnd);
    const double scene = cpu(FrameProfileStage::ScenePublish) +
        cpu(FrameProfileStage::SceneUpload);

    const auto print_cpu = [font, statistics](
                               const char* label, FrameProfileStage stage)
    {
        const FrameStatisticsMetric& metric =
            statistics->cpu[static_cast<std::size_t>(stage)];
        if (metric.available)
            font->OutNext("    %-12s %2.3fms", label, metric.milliseconds);
        else
            font->OutNext("    %-12s n/a", label);
    };

    font->OutNext("R5 CPU (latest completed frame):");
    font->OutNext("  waits:     %2.3fms", waits);
    font->OutNext("  acquire:   %2.3fms", cpu(FrameProfileStage::AcquireImage));
    font->OutNext("  commands:  %2.3fms", commands);
    font->OutNext("  scene:     %2.3fms", scene);
    print_cpu("publish", FrameProfileStage::ScenePublish);
    print_cpu("upload total", FrameProfileStage::SceneUpload);
    print_cpu("scan", FrameProfileStage::SceneScan);
    print_cpu("cache build", FrameProfileStage::SceneCacheBuild);
    print_cpu("buffer prep", FrameProfileStage::SceneBufferPrepare);
    print_cpu("buffer copy", FrameProfileStage::SceneBufferCopy);
    print_cpu("descriptors", FrameProfileStage::SceneDescriptors);
    font->OutNext("  graph set: %2.3fms", cpu(FrameProfileStage::GraphSetup));
    font->OutNext("  graph rec: %2.3fms", cpu(FrameProfileStage::GraphRecord));
    font->OutNext("  submit:    %2.3fms", cpu(FrameProfileStage::QueueSubmit));
    font->OutNext("  present call: %2.3fms", cpu(FrameProfileStage::QueuePresent));

    double gpu_total = 0.0;
    bool gpu_available = false;
    for (const FrameStatisticsNode& node : statistics->nodes)
    {
        if (node.active && node.gpu.available)
        {
            gpu_total += node.gpu.milliseconds;
            gpu_available = true;
        }
    }

    if (gpu_available)
        font->OutNext("R5 GRAPH GPU node sum: %2.3fms", gpu_total);
    else
        font->OutNext("R5 GRAPH GPU node sum: n/a");

    std::array<double, xray::render::r5::R5SunCascadeCount> sun_gpu = {};
    std::array<bool, xray::render::r5::R5SunCascadeCount> sun_gpu_available = {};
    for (const FrameStatisticsNode& node : statistics->nodes)
    {
        if (!node.active || !node.gpu.available)
            continue;
        for (std::size_t cascade = 0;
             cascade != xray::render::r5::R5SunCascadeCount; ++cascade)
        {
            const std::string suffix = std::to_string(cascade);
            if (node.name == "gameplay_sun_cull" + suffix ||
                node.name == "gameplay_sun_shadow" + suffix ||
                node.name == "gameplay_sun_shadow_opaque" + suffix)
            {
                sun_gpu[cascade] += node.gpu.milliseconds;
                sun_gpu_available[cascade] = true;
            }
        }
    }
    if (std::ranges::all_of(sun_gpu_available, std::identity{}))
    {
        const double sun_total =
            sun_gpu[0] + sun_gpu[1] + sun_gpu[2];
        font->OutNext("R5 SUN GPU: %2.3fms (near %.3f mid %.3f far %.3f)",
            sun_total, sun_gpu[0], sun_gpu[1], sun_gpu[2]);
    }
    else
    {
        font->OutNext("R5 SUN GPU: n/a");
    }
    font->OutNext("R5 LOCAL SHADOW MAPS: %u, drawn in this frame: %u",
        static_cast<u32>(m_impl->shadow_maps),
        static_cast<u32>(m_impl->shadow_maps_drawn));
    font->OutNext("  node                CPU ms   GPU ms");

    constexpr std::string_view gameplay_prefix = "gameplay_";
    for (const FrameStatisticsNode& node : statistics->nodes)
    {
        if (!node.active)
            continue;

        const char* name = node.name.rfind(gameplay_prefix, 0) == 0 ?
            node.name.c_str() + gameplay_prefix.size() : node.name.c_str();
        if (node.gpu.available)
        {
            font->OutNext("  %-17s %7.3f  %7.3f", name,
                node.cpu.milliseconds, node.gpu.milliseconds);
        }
        else
        {
            font->OutNext("  %-17s %7.3f      n/a", name, node.cpu.milliseconds);
        }
    }
    return true;
}
void R5RenderInterface::RenderToTarget(RRT target)
{
    // CRenderDevice never schedules rtSVP frames for R5.
    if (target == rtPDA)
        m_impl->device.capture_ui();
}
void R5RenderInterface::ScreenshotImpl(ScreenshotMode mode, LPCSTR name, CMemoryWriter* writer)
{
    if (mode == SM_FOR_GAMESAVE && !writer)
    {
        m_impl->device.queue_save_picture(name);
        return;
    }
    if (mode != SM_NORMAL || writer)
    {
        unsupported("this screenshot mode");
        return;
    }

    string64 timestamp_buffer;
    string_path filename;
    xr_sprintf(filename, sizeof(filename), "ss_%s_%s_(%s).png", Core.UserName,
        timestamp(timestamp_buffer),
        g_pGameLevel ? g_pGameLevel->name().c_str() : "mainmenu");
    if (!m_impl->device.queue_screenshot(filename))
        Msg("! R5 screenshot request rejected: %s", filename);
}

void R5RenderInterface::set_view_projection(const Fmatrix& view, const Fmatrix& projection)
{
    m_impl->view = view;
    m_impl->projection = projection;
}

void R5RenderInterface::set_previous_view_projection(const Fmatrix& view, const Fmatrix& projection)
{
    m_impl->previous_view = view;
    m_impl->previous_projection = projection;
}

bool R5RenderInterface::ready() const noexcept
{
    return m_impl->created;
}

bool R5RenderInterface::drain_released_resources() noexcept
{
    retire_queued_models();
    return !m_impl->device.recording_active() && m_impl->collect_released_resources();
}

bool R5RenderInterface::install_bootstrap_sampled_opaque(const void* dds_bytes,
    std::size_t dds_size) noexcept
{
    if (!m_impl || m_impl->sampled_bootstrap_installed || !m_impl->controlled_renderables[0] ||
        !m_impl->controlled_renderables[0]->valid() || !m_impl->controlled_renderables[0]->visual())
    {
        return false;
    }

    const xray::render::r5::DdsParseResult parsed =
        xray::render::r5::parse_dds(dds_bytes, dds_size);
    if (!parsed || parsed.info.array_layers != 1 || parsed.info.cube)
        return false;

    TextureHandle texture = m_impl->device.create_sampled_image(parsed.image_description());
    if (!valid_handle_value(texture))
        return false;

    xray::render::r5::SampledImageInfo uploaded_info;
    if (!m_impl->device.sampled_image_info(texture, uploaded_info) ||
        uploaded_info.format != parsed.info.format || uploaded_info.width != parsed.info.width ||
        uploaded_info.height != parsed.info.height ||
        uploaded_info.mip_levels != parsed.info.mip_levels ||
        uploaded_info.array_layers != parsed.info.array_layers ||
        uploaded_info.cube != parsed.info.cube || uploaded_info.srgb != parsed.info.srgb)
    {
        const bool destroyed = m_impl->device.destroy_sampled_image(texture);
        R_ASSERT2(destroyed, "R5 sampled bootstrap texture rollback failed");
        return false;
    }

    xray::render::r5::SampledOpaqueMaterialHandle backend_material =
        m_impl->device.create_sampled_opaque_material(
            texture, {}, R4MaterialRecipe::Opaque, {}, {});
    if (!valid_handle_value(backend_material))
    {
        const bool destroyed = m_impl->device.destroy_sampled_image(texture);
        R_ASSERT2(destroyed, "R5 sampled bootstrap texture rollback failed");
        return false;
    }

    const WorldPipelineHandle pipeline = m_impl->device.bootstrap_sampled_opaque_pipeline();
    auto material =
        publish_sampled_opaque_material(backend_material, texture, {}, pipeline, uploaded_info);
    if (!material)
    {
        const bool material_destroyed =
            m_impl->device.destroy_sampled_opaque_material(backend_material);
        const bool texture_destroyed =
            material_destroyed && m_impl->device.destroy_sampled_image(texture);
        R_ASSERT2(material_destroyed && texture_destroyed,
            "R5 sampled bootstrap material publication rollback failed");
        return false;
    }

    const StaticMeshData mesh_data = xray::render::r5::make_static_mesh_data(
        sampled_quad_vertices.data(), sampled_quad_vertices.size(), sampled_quad_indices.data(),
        sampled_quad_indices.size());
    MeshHandle mesh = create_static_mesh(mesh_data);
    std::shared_ptr<const GeometryRecord> geometry;
    R5RenderVisual* visual = nullptr;

    const auto rollback = [&]() noexcept
    {
        bool clean = true;
        if (visual)
        {
            clean = destroy_visual(visual) && clean;
            geometry.reset();
            mesh = {};
        }
        else if (geometry)
        {
            clean = m_impl->rollback_unpublished_geometry(geometry.get()) && clean;
            geometry.reset();
        }
        if (valid_handle_value(mesh))
            clean = destroy_static_mesh(mesh) && clean;
        clean = release_sampled_opaque_material(material) && clean;
        return clean;
    };

    if (!valid_handle_value(mesh))
    {
        const bool clean = rollback();
        R_ASSERT2(clean, "R5 sampled bootstrap mesh rollback failed");
        return false;
    }
    geometry = create_sampled_opaque_geometry_record(mesh, material, sampled_quad_slice,
        sampled_quad_bounds);
    if (!geometry)
    {
        const bool clean = rollback();
        R_ASSERT2(clean, "R5 sampled bootstrap geometry rollback failed");
        return false;
    }
    visual = create_visual(geometry);
    if (!visual)
    {
        const bool clean = rollback();
        R_ASSERT2(clean, "R5 sampled bootstrap visual rollback failed");
        return false;
    }

    // Publication is the final fallible operation. All owned resources are
    // complete and privately retained until the existing producer accepts this
    // visual.
    R5RenderVisual* displaced_visual = m_impl->controlled_renderables[0]->visual();
    if (!m_impl->controlled_renderables[0]->replace_visual(*visual))
    {
        const bool clean = rollback();
        R_ASSERT2(clean, "R5 sampled bootstrap producer replacement rollback failed");
        return false;
    }

    m_impl->bootstrap_visual = visual;
    if (displaced_visual && displaced_visual != visual)
    {
        const bool destroyed = destroy_visual(displaced_visual);
        R_ASSERT2(destroyed, "R5 displaced bootstrap visual release failed");
    }
    m_impl->sampled_bootstrap_installed = true;
    return true;
}

GeometryOwnerToken R5RenderInterface::geometry_owner_token() const noexcept
{
    return m_impl->owner_token;
}

MeshHandle R5RenderInterface::create_static_mesh(const StaticMeshData& mesh) noexcept
{
    Impl::MeshEntry* available = nullptr;
    for (auto& entry : m_impl->meshes)
    {
        if (!valid_handle_value(entry.handle))
        {
            available = &entry;
            break;
        }
    }
    if (!available)
        return {};

    ++m_impl->mesh_upload_count;
    m_impl->mesh_upload_bytes += mesh.vertex_bytes.size + mesh.index_bytes.size;
    if (m_impl->mesh_upload_count <= 16 || (m_impl->mesh_upload_count & 255u) == 0)
    {
        Msg("* R5 mesh uploads: count=%zu payload_mb=%llu", m_impl->mesh_upload_count,
            static_cast<unsigned long long>(m_impl->mesh_upload_bytes / (1024 * 1024)));
        FlushLog();
    }
    const MeshHandle handle = m_impl->device.create_static_mesh(mesh);
    if (!valid_handle_value(handle))
        return {};
    available->handle = handle;
    return handle;
}

bool R5RenderInterface::destroy_static_mesh(MeshHandle& mesh) noexcept
{
    const std::size_t mesh_index = m_impl->mesh_entry_index(mesh);
    if (mesh_index >= m_impl->meshes.size())
        return false;
    Impl::MeshEntry& entry = m_impl->meshes[mesh_index];
    if (entry.geometry_count != 0 || entry.release_requested)
        return false;
    entry.release_requested = true;
    m_impl->release_scan_pending = true;
    if (!m_impl->collect_released_resources())
        return false;
    mesh = {};
    return true;
}

std::shared_ptr<const SampledOpaqueMaterialRecord> R5RenderInterface::
    publish_sampled_opaque_material(SampledOpaqueMaterialHandle handle, TextureHandle texture,
        TextureHandle lightmap, WorldPipelineHandle pipeline,
        const SampledImageInfo& image) noexcept
{
    const auto reject = [&](LPCSTR reason) noexcept
        -> std::shared_ptr<const SampledOpaqueMaterialRecord>
    {
        Msg("[DEBUG-r5-material-publish] publish rejected reason='%s' "
            "material=%llu:%u:%u texture=%llu:%u:%u lightmap=%llu:%u:%u "
            "pipeline=%llu:%u:%u image=%ux%u mips=%u layers=%u format=%u "
            "cube=%u srgb=%u",
            reason, static_cast<unsigned long long>(handle.owner), handle.slot, handle.generation,
            static_cast<unsigned long long>(texture.owner), texture.slot, texture.generation,
            static_cast<unsigned long long>(lightmap.owner), lightmap.slot, lightmap.generation,
            static_cast<unsigned long long>(pipeline.owner), pipeline.slot, pipeline.generation,
            image.width, image.height, image.mip_levels, image.array_layers,
            static_cast<unsigned>(image.format), image.cube ? 1u : 0u,
            image.srgb ? 1u : 0u);
        FlushLog();
        return {};
    };
    if (!valid_owner_token(m_impl->owner_token) || !valid_handle_value(handle) ||
        !valid_handle_value(texture) || !valid_handle_value(pipeline) ||
        handle.owner != texture.owner || pipeline.owner != texture.owner ||
        (valid_handle_value(lightmap) && lightmap.owner != texture.owner) || image.width == 0 ||
        image.height == 0 || image.mip_levels == 0 || image.array_layers != 1 || image.cube ||
        image.srgb != texture_format_srgb(image.format))
    {
        return reject("input contract");
    }

    TextureHandle backend_texture;
    SampledImageInfo backend_image;
    if (!m_impl->device.sampled_opaque_material_texture(handle, backend_texture) ||
        backend_texture != texture || !m_impl->device.sampled_image_info(texture, backend_image) ||
        backend_image.format != image.format || backend_image.width != image.width ||
        backend_image.height != image.height || backend_image.mip_levels != image.mip_levels ||
        backend_image.array_layers != image.array_layers || backend_image.cube != image.cube ||
        backend_image.srgb != image.srgb)
    {
        return reject("backend material or image mismatch");
    }

    WorldPipelineCompatibility compatibility;
    const MainPassCompatibility main_pass = m_impl->device.main_pass_compatibility();
    if (!m_impl->device.world_pipeline_compatibility(pipeline, compatibility) ||
        compatibility.handle != pipeline ||
        compatibility.draw_kind != WorldDrawKind::SampledOpaque ||
        compatibility.topology != WorldTopology::TriangleList ||
        !complete_layout_equal(compatibility.vertex_layout, vertex_position_texcoord_layout()) ||
        !valid(validate_main_pass_compatibility(main_pass)) || compatibility.main_pass != main_pass)
    {
        return reject("pipeline compatibility mismatch");
    }

    for (const auto& entry : m_impl->materials)
    {
        if (entry.record && entry.record->handle() == handle)
        {
            const bool matches = !entry.release_requested && entry.record->texture() == texture &&
                entry.record->lightmap() == lightmap && entry.record->pipeline() == pipeline &&
                entry.record->image().format == image.format &&
                entry.record->image().width == image.width &&
                entry.record->image().height == image.height &&
                entry.record->image().mip_levels == image.mip_levels &&
                entry.record->image().array_layers == image.array_layers &&
                entry.record->image().cube == image.cube && entry.record->image().srgb == image.srgb;
            return matches ? entry.record : reject("existing material record mismatch");
        }
    }

    if (!m_impl->device.retain_sampled_opaque_material(handle))
        return reject("backend material retain failed");

    std::size_t texture_index = m_impl->world_textures.size();
    for (std::size_t index = 0; index < m_impl->world_textures.size(); ++index)
    {
        if (m_impl->world_textures[index].handle == texture)
        {
            texture_index = index;
            break;
        }
    }
    const bool new_texture = texture_index == m_impl->world_textures.size();
    std::size_t lightmap_index = m_impl->world_textures.size() + (new_texture ? 1 : 0);
    SampledImageInfo lightmap_image;
    if (valid_handle_value(lightmap))
    {
        for (std::size_t index = 0; index < m_impl->world_textures.size(); ++index)
        {
            if (m_impl->world_textures[index].handle == lightmap)
            {
                lightmap_index = index;
                lightmap_image = m_impl->world_textures[index].image;
                break;
            }
        }
        if (lightmap_index >= m_impl->world_textures.size() &&
            !m_impl->device.sampled_image_info(lightmap, lightmap_image))
        {
            const bool released = m_impl->device.release_sampled_opaque_material(handle);
            R_ASSERT2(released, "R5 sampled material retain rollback failed");
            return reject("new lightmap metadata unavailable");
        }
    }
    const bool new_lightmap =
        valid_handle_value(lightmap) && lightmap_index >= m_impl->world_textures.size();
    try
    {
        if (new_texture)
            m_impl->world_textures.push_back({{}, texture, image, 0});
        if (new_lightmap)
        {
            lightmap_index = m_impl->world_textures.size();
            m_impl->world_textures.push_back({{}, lightmap, lightmap_image, 0});
        }
    }
    catch (...)
    {
        const bool released = m_impl->device.release_sampled_opaque_material(handle);
        R_ASSERT2(released, "R5 sampled material retain rollback failed");
        return reject("world texture registry allocation failed");
    }

    for (auto& entry : m_impl->materials)
    {
        if (entry.record)
            continue;
        const std::size_t registry_index =
            static_cast<std::size_t>(&entry - m_impl->materials.data());
        try
        {
            entry.record = std::shared_ptr<const SampledOpaqueMaterialRecord>(
                new SampledOpaqueMaterialRecord(m_impl->owner_token, registry_index, handle,
                    texture, lightmap, pipeline, image));
            entry.texture_index = texture_index;
            ++m_impl->world_textures[texture_index].material_count;
            if (valid_handle_value(lightmap))
            {
                entry.lightmap_texture_index = lightmap_index;
                ++m_impl->world_textures[lightmap_index].material_count;
            }
            return entry.record;
        }
        catch (...)
        {
            entry = {};
            if (new_lightmap)
                m_impl->world_textures.pop_back();
            if (new_texture)
                m_impl->world_textures.pop_back();
            const bool released = m_impl->device.release_sampled_opaque_material(handle);
            R_ASSERT2(released, "R5 sampled material retain rollback failed");
            return reject("material record allocation failed");
        }
    }
    if (new_lightmap)
        m_impl->world_textures.pop_back();
    if (new_texture)
        m_impl->world_textures.pop_back();
    const bool released = m_impl->device.release_sampled_opaque_material(handle);
    R_ASSERT2(released, "R5 sampled material retain rollback failed");
    return reject("material registry exhausted");
}

bool R5RenderInterface::release_sampled_opaque_material(
    std::shared_ptr<const SampledOpaqueMaterialRecord>& material) noexcept
{
    if (!material)
        return false;
    Impl::MaterialEntry* entry = m_impl->material_entry(material.get());
    const bool owned = material->owner() == m_impl->owner_token;
    if (!entry || !owned)
    {
        material.reset();
        return false;
    }
    if (entry->geometry_count == 0)
    {
        entry->release_requested = true;
        m_impl->release_scan_pending = true;
    }
    material.reset();
    return m_impl->collect_released_resources();
}

std::shared_ptr<const GeometryRecord> R5RenderInterface::create_geometry_record(
    MeshHandle mesh, WorldPipelineHandle pipeline, const GeometrySlice& slice,
    const xray::render::r5::GeometryBounds& bounds) noexcept
{
    const std::size_t mesh_index = m_impl->mesh_entry_index(mesh);
    if (!valid_owner_token(m_impl->owner_token) || mesh_index >= m_impl->meshes.size() ||
        m_impl->meshes[mesh_index].release_requested ||
        !valid(xray::render::r5::validate_geometry_bounds(bounds)) ||
        !m_impl->device.validate_geometry_slice(mesh, slice))
    {
        return {};
    }

    WorldPipelineCompatibility compatibility;
    const MainPassCompatibility main_pass = m_impl->device.main_pass_compatibility();
    const IndexedDraw validation = {mesh,
        {},
        slice.first_index,
        slice.index_count,
        static_cast<std::int32_t>(slice.first_vertex),
        pipeline};
    if (!m_impl->device.world_pipeline_compatibility(pipeline, compatibility) ||
        compatibility.handle != pipeline ||
        compatibility.draw_kind != WorldDrawKind::PositionColor ||
        compatibility.topology != WorldTopology::TriangleList ||
        !valid(xray::render::r5::validate_world_pipeline_compatibility(compatibility)) ||
        !valid(xray::render::r5::validate_main_pass_compatibility(main_pass)) ||
        compatibility.main_pass != main_pass || !m_impl->device.validate_indexed_draw(validation))
    {
        return {};
    }

    for (auto& entry : m_impl->geometries)
    {
        if (!entry.record || entry.pending_release || entry.record->mesh() != mesh ||
            entry.record->pipeline() != pipeline || entry.record->slice() != slice ||
            entry.record->bounds() != bounds)
        {
            continue;
        }
        return entry.record;
    }

    for (auto& entry : m_impl->geometries)
    {
        if (entry.record)
            continue;
        const std::size_t registry_index =
            static_cast<std::size_t>(&entry - m_impl->geometries.data());
        try
        {
            entry.record = std::shared_ptr<const GeometryRecord>(new GeometryRecord(
                m_impl->owner_token, registry_index, mesh, pipeline, slice, bounds));
            entry.mesh_index = mesh_index;
            ++m_impl->meshes[mesh_index].geometry_count;
            return entry.record;
        }
        catch (...)
        {
            entry = {};
            return {};
        }
    }
    return {};
}

std::shared_ptr<const GeometryRecord> R5RenderInterface::create_sampled_opaque_geometry_record(
    MeshHandle mesh, std::shared_ptr<const SampledOpaqueMaterialRecord> material,
    const GeometrySlice& slice, const xray::render::r5::GeometryBounds& bounds) noexcept
{
    const std::size_t mesh_index = m_impl->mesh_entry_index(mesh);
    const std::size_t material_index =
        material ? m_impl->material_entry_index(material.get()) : m_impl->materials.size();
    if (!valid_owner_token(m_impl->owner_token) || mesh_index >= m_impl->meshes.size() ||
        m_impl->meshes[mesh_index].release_requested ||
        material_index >= m_impl->materials.size() ||
        m_impl->materials[material_index].release_requested ||
        m_impl->materials[material_index].record.get() != material.get() ||
        material->owner() != m_impl->owner_token ||
        material->handle().owner != material->texture().owner ||
        material->pipeline().owner != material->texture().owner ||
        !valid(validate_world_material_contract(WorldDrawKind::SampledOpaque,
            WorldTopology::TriangleList, material->handle())) ||
        !valid(validate_geometry_bounds(bounds)) ||
        !m_impl->device.validate_geometry_slice(mesh, slice))
    {
        return {};
    }

    WorldPipelineCompatibility compatibility;
    const MainPassCompatibility main_pass = m_impl->device.main_pass_compatibility();
    const IndexedDraw validation = {mesh,
        {},
        slice.first_index,
        slice.index_count,
        static_cast<std::int32_t>(slice.first_vertex),
        material->pipeline(),
        WorldDrawKind::SampledOpaque,
        WorldTopology::TriangleList,
        material->handle()};
    if (!m_impl->device.world_pipeline_compatibility(material->pipeline(), compatibility) ||
        compatibility.handle != material->pipeline() ||
        compatibility.draw_kind != WorldDrawKind::SampledOpaque ||
        compatibility.topology != WorldTopology::TriangleList ||
        !complete_layout_equal(compatibility.vertex_layout, vertex_position_texcoord_layout()) ||
        !valid(validate_main_pass_compatibility(main_pass)) ||
        compatibility.main_pass != main_pass || !m_impl->device.validate_indexed_draw(validation))
    {
        return {};
    }

    for (auto& entry : m_impl->geometries)
    {
        if (entry.record && !entry.pending_release && entry.record->mesh() == mesh &&
            entry.record->pipeline() == material->pipeline() && entry.record->slice() == slice &&
            entry.record->bounds() == bounds &&
            entry.record->draw_kind() == WorldDrawKind::SampledOpaque &&
            entry.record->material().get() == material.get())
        {
            return entry.record;
        }
    }

    for (auto& entry : m_impl->geometries)
    {
        if (entry.record)
            continue;
        const std::size_t registry_index =
            static_cast<std::size_t>(&entry - m_impl->geometries.data());
        try
        {
            entry.record = std::shared_ptr<const GeometryRecord>(new GeometryRecord(
                m_impl->owner_token, registry_index, mesh, std::move(material), slice, bounds));
            entry.mesh_index = mesh_index;
            entry.material_index = material_index;
            ++m_impl->meshes[mesh_index].geometry_count;
            ++m_impl->materials[material_index].geometry_count;
            return entry.record;
        }
        catch (...)
        {
            entry = {};
            return {};
        }
    }
    return {};
}

bool R5RenderInterface::release_geometry(std::shared_ptr<const GeometryRecord>& geometry) noexcept
{
    Impl::GeometryEntry* entry = geometry ? m_impl->geometry_entry(geometry.get()) : nullptr;
    if (!entry || entry->visual_count != 0 || entry->pending_release ||
        m_impl->queued_geometry(geometry.get()))
    {
        return false;
    }
    const std::size_t mesh_index = entry->mesh_index;
    entry->pending_release = true;
    if (!m_impl->request_mesh_release_if_unused(mesh_index))
    {
        entry->pending_release = false;
        return false;
    }
    geometry.reset();
    return m_impl->collect_released_resources();
}

R5RenderVisual* R5RenderInterface::create_visual(
    std::shared_ptr<const GeometryRecord> geometry) noexcept
{
    Impl::GeometryEntry* entry = geometry ? m_impl->geometry_entry(geometry.get()) : nullptr;
    if (!entry || entry->pending_release || geometry->owner() != m_impl->owner_token ||
        !valid_owner_token(m_impl->owner_token))
    {
        return nullptr;
    }

    const std::size_t visual_slot = m_impl->acquire_visual_slot();
    if (visual_slot >= m_impl->visuals.size())
        return nullptr;
    std::unique_ptr<R5RenderVisual> visual;
    try
    {
        visual = std::make_unique<R5RenderVisual>(*this, m_impl->owner_token, std::move(geometry));
    }
    catch (...)
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    if (!visual->belongs_to(*this, m_impl->owner_token))
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    R5RenderVisual* result = visual.get();
    if (!m_impl->publish_visual(visual_slot, std::move(visual)))
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    ++entry->visual_count;
    return result;
}

R5RenderVisual* R5RenderInterface::create_hierarchy_visual(
    u32 type, const xray::render::r5::GeometryBounds& bounds) noexcept
{
    if ((type != MT_HIERRARHY && type != MT_LOD && type != MT_PARTICLE_EFFECT &&
            !is_skeletal_visual_type(type)) ||
        !valid_owner_token(m_impl->owner_token) || !valid(validate_geometry_bounds(bounds)))
    {
        return nullptr;
    }
    const std::size_t visual_slot = m_impl->acquire_visual_slot();
    if (visual_slot >= m_impl->visuals.size())
        return nullptr;
    std::unique_ptr<R5RenderVisual> visual;
    try
    {
        visual = std::unique_ptr<R5RenderVisual>(
            new R5RenderVisual(*this, m_impl->owner_token, type, bounds));
    }
    catch (...)
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    if (!visual->belongs_to(*this, m_impl->owner_token))
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    R5RenderVisual* result = visual.get();
    if (!m_impl->publish_visual(visual_slot, std::move(visual)))
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    return result;
}

R5RenderVisual* R5RenderInterface::create_tree_visual(
    u32 type, const xray::render::r5::GeometryBounds& bounds) noexcept
{
    if ((type != MT_TREE_ST && type != MT_TREE_PM) || !valid_owner_token(m_impl->owner_token) ||
        !valid(validate_geometry_bounds(bounds)))
    {
        return nullptr;
    }
    const std::size_t visual_slot = m_impl->acquire_visual_slot();
    if (visual_slot >= m_impl->visuals.size())
        return nullptr;
    std::unique_ptr<R5RenderVisual> visual;
    try
    {
        visual = std::unique_ptr<R5RenderVisual>(
            new R5RenderVisual(*this, m_impl->owner_token, type, bounds));
    }
    catch (...)
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    R5RenderVisual* result = visual.get();
    if (!m_impl->publish_visual(visual_slot, std::move(visual)))
    {
        m_impl->release_visual_slot(visual_slot);
        return nullptr;
    }
    return result;
}

R5RenderVisual* R5RenderInterface::duplicate_visual(const R5RenderVisual& visual) noexcept
{
    if (!m_impl->owns_visual_address(&visual) || !visual.belongs_to(*this, m_impl->owner_token))
    {
        return nullptr;
    }
    ++m_impl->visual_duplicate_count;
    if ((m_impl->visual_duplicate_count & 255u) == 0)
    {
        Msg("* R5 visual duplicates: count=%zu live=%zu", m_impl->visual_duplicate_count,
            m_impl->live_visual_count);
        FlushLog();
    }
    R5RenderVisual* duplicate = nullptr;
    if (visual.visual_type() == MT_HIERRARHY)
    {
        duplicate = create_hierarchy_visual(
            MT_HIERRARHY, {{visual.visibility_.sphere.P.x, visual.visibility_.sphere.P.y,
                               visual.visibility_.sphere.P.z},
                              visual.visibility_.sphere.R,
                              {visual.visibility_.box.min.x, visual.visibility_.box.min.y,
                                  visual.visibility_.box.min.z},
                              {visual.visibility_.box.max.x, visual.visibility_.box.max.y,
                                  visual.visibility_.box.max.z}});
        if (!duplicate)
            return nullptr;
        duplicate->owns_children_ = true;
        for (R5RenderVisual* child : visual.children_)
        {
            R5RenderVisual* child_copy = child ? duplicate_visual(*child) : nullptr;
            if (!child_copy)
            {
                R5RenderVisual* rollback = duplicate;
                const bool destroyed = destroy_visual(rollback);
                R_ASSERT2(destroyed, "R5 hierarchy duplication rollback failed");
                return nullptr;
            }
            try
            {
                duplicate->children_.push_back(child_copy);
            }
            catch (...)
            {
                R5RenderVisual* orphan = child_copy;
                destroy_visual(orphan);
                R5RenderVisual* rollback = duplicate;
                const bool destroyed = destroy_visual(rollback);
                R_ASSERT2(destroyed, "R5 hierarchy duplication allocation rollback failed");
                return nullptr;
            }
        }
    }
    else if (is_skeletal_visual_type(visual.visual_type()))
    {
        const R5SkeletalVisual* skeletal = dynamic_cast<const R5SkeletalVisual*>(&visual);
        if (!skeletal)
            return nullptr;
        std::unique_ptr<R5SkeletalVisual> clone =
            R5SkeletalVisual::Clone(*this, m_impl->owner_token, *skeletal);
        if (!clone || !clone->belongs_to(*this, m_impl->owner_token))
            return nullptr;
        const std::size_t visual_slot = m_impl->acquire_visual_slot();
        if (visual_slot < m_impl->visuals.size())
        {
            duplicate = clone.get();
            if (!m_impl->publish_visual(visual_slot, std::move(clone)))
            {
                duplicate = nullptr;
                m_impl->release_visual_slot(visual_slot);
            }
        }
        if (!duplicate)
            return nullptr;

        duplicate->owns_children_ = !visual.children_.empty();
        for (R5RenderVisual* child : visual.children_)
        {
            R5RenderVisual* child_copy = child ? duplicate_visual(*child) : nullptr;
            if (!child_copy)
            {
                R5RenderVisual* rollback = duplicate;
                const bool destroyed = destroy_visual(rollback);
                R_ASSERT2(destroyed, "R5 skeletal duplication rollback failed");
                return nullptr;
            }
            try
            {
                duplicate->children_.push_back(child_copy);
            }
            catch (...)
            {
                R5RenderVisual* orphan = child_copy;
                destroy_visual(orphan);
                R5RenderVisual* rollback = duplicate;
                const bool destroyed = destroy_visual(rollback);
                R_ASSERT2(destroyed, "R5 skeletal duplication allocation rollback failed");
                return nullptr;
            }
        }
    }
    else if (visual.visual_type() == MT_LOD)
    {
        duplicate = create_hierarchy_visual(
            visual.visual_type(), {{visual.visibility_.sphere.P.x, visual.visibility_.sphere.P.y,
                                       visual.visibility_.sphere.P.z},
                                      visual.visibility_.sphere.R,
                                      {visual.visibility_.box.min.x, visual.visibility_.box.min.y,
                                          visual.visibility_.box.min.z},
                                      {visual.visibility_.box.max.x, visual.visibility_.box.max.y,
                                          visual.visibility_.box.max.z}});
        if (!duplicate)
            return nullptr;
        duplicate->lod_facets_ = visual.lod_facets_;
        duplicate->lod_factor_ = visual.lod_factor_;
        duplicate->lod_material_ = visual.lod_material_;
        duplicate->owns_children_ = true;
        for (R5RenderVisual* child : visual.children_)
        {
            R5RenderVisual* child_copy = child ? duplicate_visual(*child) : nullptr;
            if (!child_copy)
            {
                R5RenderVisual* rollback = duplicate;
                const bool destroyed = destroy_visual(rollback);
                R_ASSERT2(destroyed, "R5 LOD duplication rollback failed");
                return nullptr;
            }
            try
            {
                duplicate->children_.push_back(child_copy);
            }
            catch (...)
            {
                R5RenderVisual* orphan = child_copy;
                destroy_visual(orphan);
                R5RenderVisual* rollback = duplicate;
                const bool destroyed = destroy_visual(rollback);
                R_ASSERT2(destroyed, "R5 LOD duplication allocation rollback failed");
                return nullptr;
            }
        }
    }
    else if (visual.visual_type() == MT_PARTICLE_EFFECT)
    {
        duplicate = create_hierarchy_visual(
            visual.visual_type(), {{visual.visibility_.sphere.P.x, visual.visibility_.sphere.P.y,
                                       visual.visibility_.sphere.P.z},
                                      visual.visibility_.sphere.R,
                                      {visual.visibility_.box.min.x, visual.visibility_.box.min.y,
                                          visual.visibility_.box.min.z},
                                      {visual.visibility_.box.max.x, visual.visibility_.box.max.y,
                                          visual.visibility_.box.max.z}});
        if (!duplicate)
            return nullptr;
    }
    else if (visual.visual_type() == MT_TREE_ST || visual.visual_type() == MT_TREE_PM)
    {
        duplicate = create_tree_visual(
            visual.visual_type(), {{visual.visibility_.sphere.P.x, visual.visibility_.sphere.P.y,
                                       visual.visibility_.sphere.P.z},
                                      visual.visibility_.sphere.R,
                                      {visual.visibility_.box.min.x, visual.visibility_.box.min.y,
                                          visual.visibility_.box.min.z},
                                      {visual.visibility_.box.max.x, visual.visibility_.box.max.y,
                                          visual.visibility_.box.max.z}});
        if (!duplicate)
            return nullptr;
        duplicate->tree_mesh_ = visual.tree_mesh_;
        duplicate->tree_slice_ = visual.tree_slice_;
        try
        {
            duplicate->tree_lods_ = visual.tree_lods_;
        }
        catch (...)
        {
            R5RenderVisual* rollback = duplicate;
            const bool destroyed = destroy_visual(rollback);
            R_ASSERT2(destroyed, "R5 tree duplication allocation rollback failed");
            return nullptr;
        }
        duplicate->tree_material_ = visual.tree_material_;
        duplicate->tree_transform_ = visual.tree_transform_;
        std::copy(std::begin(visual.tree_color_scale_), std::end(visual.tree_color_scale_),
            std::begin(duplicate->tree_color_scale_));
        std::copy(std::begin(visual.tree_color_bias_), std::end(visual.tree_color_bias_),
            std::begin(duplicate->tree_color_bias_));
        duplicate->tree_static_ = visual.tree_static_;
    }
    else
    {
        duplicate = create_visual(visual.geometry());
        if (!duplicate)
            return nullptr;
    }
    duplicate->visibility_ = visual.visibility_;
    duplicate->flags = visual.flags;
    duplicate->type_ = visual.type_;
    duplicate->deferred_static_lmh_mesh_ = visual.deferred_static_lmh_mesh_;
    duplicate->deferred_static_lmh_slice_ = visual.deferred_static_lmh_slice_;
    duplicate->shader_identity_ = visual.shader_identity_;
    duplicate->texture_identity_ = visual.texture_identity_;
    duplicate->default_shader_identity_ = visual.default_shader_identity_;
    duplicate->default_texture_identity_ = visual.default_texture_identity_;
    duplicate->shader_override_ = visual.shader_override_;
    duplicate->texture_override_ = visual.texture_override_;
    duplicate->particle_name_ = visual.particle_name_;
    duplicate->particle_parent_ = visual.particle_parent_;
    duplicate->particle_velocity_ = visual.particle_velocity_;
    duplicate->particle_elapsed_ms_ = visual.particle_elapsed_ms_;
    duplicate->particle_device_created_ = visual.particle_device_created_;
    duplicate->particle_playing_ = visual.particle_playing_;
    duplicate->particle_hud_ = visual.particle_hud_;
    return duplicate;
}

bool R5RenderInterface::destroy_visual(R5RenderVisual*& visual) noexcept
{
    if (!visual || !m_impl->owns_visual_address(visual) ||
        !visual->belongs_to(*this, m_impl->owner_token))
    {
        return false;
    }

    const auto registered = m_impl->visual_indices.find(visual);
    if (registered == m_impl->visual_indices.end() ||
        registered->second >= m_impl->visuals.size() ||
        m_impl->visuals[registered->second].get() != visual)
        return false;
    const std::size_t visual_slot = registered->second;

    if (visual->getType() == MT_HIERRARHY || visual->getType() == MT_LOD ||
        visual->getType() == MT_TREE_ST || visual->getType() == MT_TREE_PM ||
        visual->getType() == MT_PARTICLE_EFFECT || is_skeletal_visual_type(visual->getType()))
    {
        if (visual->owns_children_)
        {
            for (R5RenderVisual*& child : visual->children_)
            {
                if (!child)
                    continue;
                if (!destroy_visual(child))
                    return false;
            }
        }
        if (!visual->release_geometry(*this, m_impl->owner_token))
            return false;
        visual->detach_owner();
        m_impl->model_pool.forget(visual);
        m_impl->visual_indices.erase(registered);
        m_impl->visuals[visual_slot].reset();
        R_ASSERT(m_impl->live_visual_count != 0);
        --m_impl->live_visual_count;
        m_impl->release_visual_slot(visual_slot);
        visual = nullptr;
        return true;
    }

    auto geometry = visual->geometry();
    Impl::GeometryEntry* entry = geometry ? m_impl->geometry_entry(geometry.get()) : nullptr;
    if (!entry || entry->visual_count == 0)
        return false;

    const bool final_visual = entry->visual_count == 1;

    if (!visual->release_geometry(*this, m_impl->owner_token))
        return false;
    visual->detach_owner();
    if (m_impl->bootstrap_visual == visual)
        m_impl->bootstrap_visual = nullptr;
    if (m_impl->bootstrap_visual_secondary == visual)
        m_impl->bootstrap_visual_secondary = nullptr;
    m_impl->model_pool.forget(visual);
    m_impl->visual_indices.erase(registered);
    m_impl->visuals[visual_slot].reset();
    R_ASSERT(m_impl->live_visual_count != 0);
    --m_impl->live_visual_count;
    m_impl->release_visual_slot(visual_slot);
    visual = nullptr;
    --entry->visual_count;
    if (final_visual)
    {
        entry->pending_release = true;
        if (entry->mesh_index >= m_impl->meshes.size() ||
            m_impl->meshes[entry->mesh_index].handle != geometry->mesh())
        {
            return false;
        }
        if (!m_impl->request_mesh_release_if_unused(entry->mesh_index))
            return false;
    }
    geometry.reset();
    const bool collected = m_impl->collect_released_resources();
    R_ASSERT2(collected, "R5 released visual resource collection failed");
    return collected;
}

WorldQueuePhase R5RenderInterface::world_queue_phase() const noexcept
{
    return m_impl->world_queue_phase;
}

bool R5RenderInterface::reset_world_queue() noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Idle &&
        m_impl->world_queue_phase != WorldQueuePhase::Consumed)
    {
        return false;
    }
    if (!m_impl->collect_released_resources())
        return false;
    m_impl->world_queue_size = 0;
    m_impl->world_queue_lods.clear();
    m_impl->particle_submissions.clear();
    m_impl->wallmark_batches.clear();
    m_impl->world_collection_failed = false;
    m_impl->hud_collection_active = false;
    m_impl->dynamic_force_exact_bones = true;
    m_impl->camera_only_draws = {};
    m_impl->shadow_only_draws = {};
    m_impl->world_queue_caster_first = m_impl->world_queue.size();
    m_impl->sun_has_casters = false;
    m_impl->static_collection_active = false;
    m_impl->static_frustum = nullptr;
    m_impl->static_visits.next_frame();
    m_impl->hud = FALSE;
    m_impl->camera_attached = FALSE;
    m_impl->invisible = FALSE;
    m_impl->world_queue_phase = WorldQueuePhase::Collecting;
    return true;
}

void R5RenderInterface::collect_visual_or_omit(R5RenderVisual* visual, const Matrix4x4& model,
    RenderDomain domain, u32 depth) noexcept
{
    if (visual && collect_visual_tree(*visual, model, domain, depth))
        return;
    if (m_impl->world_queue_size >= m_impl->world_queue.size())
        m_impl->report_omission_once("the world queue is full");
    else if (!visual)
        m_impl->report_omission_once("missing child visual");
    else
        m_impl->report_omission_once("visual was not admitted", visual->shader_identity_.c_str(),
            visual->texture_identity_.c_str());
}

bool R5RenderInterface::collect_visual_tree(R5RenderVisual& visual, const Matrix4x4& model,
    RenderDomain domain, u32 depth) noexcept
{
    if (depth > 64 || !visual.belongs_to(*this, m_impl->owner_token))
        return false;
    const bool tree_visual =
        visual.visual_type() == MT_TREE_ST || visual.visual_type() == MT_TREE_PM;
    if (domain == RenderDomain::World && !tree_visual &&
        !visual.flags.is(IRenderVisualFlags::eIgnoreOptimization) &&
        !r4_default_geometry_is_valuable(visual.getVisData(), visual.visual_type(), model,
            m_impl->static_collection_active))
    {
        return true;
    }
    EFC_Visible frustum_visibility = fcvFully;
    u32 child_frustum_mask = m_impl->static_frustum_mask;
    if (domain == RenderDomain::World && m_impl->static_collection_active && m_impl->static_frustum)
    {
        vis_data& visibility = visual.getVisData();
        frustum_visibility = m_impl->static_frustum->testSAABB(
            visibility.sphere.P, visibility.sphere.R, visibility.box.data(), child_frustum_mask);
        if (frustum_visibility == fcvNone)
            return true;
    }
    if (visual.visual_type() == MT_HIERRARHY)
    {
        if (visual.children_.empty())
            return false;
        const CFrustum* parent_frustum = m_impl->static_frustum;
        const u32 parent_frustum_mask = m_impl->static_frustum_mask;
        if (frustum_visibility == fcvFully)
            m_impl->static_frustum = nullptr;
        else
            m_impl->static_frustum_mask = child_frustum_mask;
        for (R5RenderVisual* child : visual.children_)
            collect_visual_or_omit(child, model, domain, depth + 1);
        m_impl->static_frustum = parent_frustum;
        m_impl->static_frustum_mask = parent_frustum_mask;
        return true;
    }
    if (visual.visual_type() == MT_LOD)
    {
        if (domain != RenderDomain::World || !visual.lod_material_ || visual.children_.empty() ||
            visual.lod_factor_ <= 0.f)
        {
            return false;
        }
        const float fov = std::isfinite(Device.fFOV) && Device.fFOV > EPS_S ? Device.fFOV : 67.f;
        const float screen = static_cast<float>(std::max<u32>(Device.dwWidth, 1u)) *
                             static_cast<float>(std::max<u32>(Device.dwHeight, 1u)) *
                             _sqr(90.f / fov) * (EPS_S + ps_r__LOD);
        const float ssa_discard = _sqr(ps_r__ssaDISCARD) / screen;
        const float ssa_lod_a = _sqr(ps_r2_ssaLOD_A / 3.f) / screen;
        const float ssa_lod_b = _sqr(ps_r2_ssaLOD_B / 3.f) / screen;
        const vis_data& visibility = visual.visibility_data();
        const float distance_squared =
            Device.vCameraPosition.distance_to_sqr(visibility.sphere.P) + EPS;
        const float ssa = visibility.sphere.R / distance_squared * visual.lod_factor_;
        if (!std::isfinite(ssa))
            return false;
        const std::size_t lod_material_index =
            visual.lod_material_->registry_index();
        const bool lod_forward_only =
            lod_material_index < m_impl->materials.size() &&
            (m_impl->materials[lod_material_index].forward_only ||
                m_impl->materials[lod_material_index].ordered_flags != 0);
        const bool shows_billboard =
            !lod_forward_only && ssa < ssa_lod_a && ssa >= ssa_discard;
        const auto add_billboard = [&]
        {
            const float ssa_range = std::max(ssa_lod_a - ssa_lod_b, EPS_S);
            const int alpha_value = iFloor((1.f - (ssa - ssa_lod_b) / ssa_range) * 255.f);
            const u32 opacity = static_cast<u32>(std::clamp(alpha_value, 0, 255));

            Fvector direction;
            direction.sub(visibility.sphere.P, Device.vCameraPosition);
            if (direction.square_magnitude() <= EPS_S)
                return false;
            direction.normalize();
            Fvector shift;
            shift.mul(direction, -0.5f * visibility.sphere.R);

            std::array<std::pair<float, u32>, 8> selector;
            for (u32 index = 0; index < selector.size(); ++index)
            {
                selector[index] = {
                    direction.dotproduct(visual.lod_facets_[index].normal),
                    index,
                };
            }
            std::sort(selector.begin(), selector.end(),
                [](const auto& left, const auto& right)
                { return left.first < right.first; });
            const float best = selector[7].first;
            const float next = selector[6].first;
            const float third = selector[5].first;
            const float denominator = best - third;
            const float facet_alpha = std::abs(denominator) > EPS_S
                                          ? 0.5f + 0.5f * (1.f - (next - third) / denominator)
                                          : 1.f;
            const u32 facet_factor =
                static_cast<u32>(std::clamp(iFloor(facet_alpha * 255.5f), 0, 255));
            const R5LodFacet& facet0 = visual.lod_facets_[selector[6].second];
            const R5LodFacet& facet1 = visual.lod_facets_[selector[7].second];
            static constexpr std::array<u32, 4> vertex_order = {3, 0, 2, 1};

            Impl::LodWorldSubmission submission;
            submission.material = visual.lod_material_;
            submission.sphere_center = visibility.sphere.P;
            submission.sphere_radius = visibility.sphere.R;
            const float facet_blend = static_cast<float>(facet_factor) / 255.f;
            for (std::size_t index = 0; index < submission.vertices.size(); ++index)
            {
                const u32 source_index = vertex_order[index];
                VertexLod& destination = submission.vertices[index];
                Fvector position0;
                Fvector position1;
                position0.add(facet0.vertices[source_index].position, shift);
                position1.add(facet1.vertices[source_index].position, shift);
                std::memcpy(destination.position0, &position0, sizeof(position0));
                std::memcpy(destination.position1, &position1, sizeof(position1));
                std::memcpy(destination.normal0, &facet0.normal, sizeof(facet0.normal));
                std::memcpy(destination.normal1, &facet1.normal, sizeof(facet1.normal));
                destination.sun_alpha_factor =
                    color_rgba(facet0.vertices[source_index].sun, facet1.vertices[source_index].sun,
                        opacity, facet_factor);
                std::memcpy(destination.texcoord0, &facet0.vertices[source_index].texcoord,
                    sizeof(destination.texcoord0));
                std::memcpy(destination.texcoord1, &facet1.vertices[source_index].texcoord,
                    sizeof(destination.texcoord1));
                destination.rgb_hemi0 = facet0.vertices[source_index].rgb_hemi;
                destination.rgb_hemi1 = facet1.vertices[source_index].rgb_hemi;

                xray::render::r5::R5CanonicalVertex& canonical =
                    submission.canonical_vertices[index];
                for (std::size_t component = 0; component != 3; ++component)
                {
                    canonical.position[component] =
                        position0[component] +
                        (position1[component] - position0[component]) * facet_blend;
                }
                canonical.uv0 = {facet0.vertices[source_index].texcoord.x,
                    facet0.vertices[source_index].texcoord.y};
                canonical.lod_uv1 = {facet1.vertices[source_index].texcoord.x,
                    facet1.vertices[source_index].texcoord.y};
                canonical.tangent_lod_factor = facet_factor << 24U;
                canonical.binormal_lod_opacity = opacity << 24U;
                const float hemi0 = static_cast<float>(
                    (facet0.vertices[source_index].rgb_hemi >> 24u) & 0xffu) / 255.f;
                const float hemi1 = static_cast<float>(
                    (facet1.vertices[source_index].rgb_hemi >> 24u) & 0xffu) / 255.f;
                canonical.lod_hemi =
                    (hemi0 + (hemi1 - hemi0) * facet_blend) * 3.1f;
            }
            try
            {
                m_impl->world_queue_lods.push_back(std::move(submission));
            }
            catch (...)
            {
                return false;
            }
            return true;
        };
        const auto walk_children = [&]
        {
            const CFrustum* parent_frustum = m_impl->static_frustum;
            const u32 parent_frustum_mask = m_impl->static_frustum_mask;
            if (frustum_visibility == fcvFully)
                m_impl->static_frustum = nullptr;
            else
                m_impl->static_frustum_mask = child_frustum_mask;
            for (R5RenderVisual* child : visual.children_)
                collect_visual_or_omit(child, model, domain, depth + 1);
            m_impl->static_frustum = parent_frustum;
            m_impl->static_frustum_mask = parent_frustum_mask;
        };
        return m_impl->static_visits.visit_lod(
            m_impl->static_collection_active ? &visual : nullptr,
            shows_billboard, ssa > ssa_lod_b, add_billboard, walk_children);
    }
    if (is_skeletal_visual_type(visual.visual_type()))
        return collect_skeletal_visual(visual, model, domain);
    if (visual.visual_type() == MT_PARTICLE_EFFECT)
    {
        if (!visual.children_.empty())
        {
            for (R5RenderVisual* child : visual.children_)
                collect_visual_or_omit(child, model, domain, depth + 1);
            return true;
        }
        // Particles cast no shadow.
        if (m_impl->shadow_phase)
            return true;
        if (!visual.particle_playing_ || !visual.particle_definition_ ||
            visual.particle_effect_handle_ < 0)
        {
            return true;
        }
        PAPI::Particle* particles = nullptr;
        u32 particle_count = 0;
        PAPI::ParticleManager()->GetParticles(
            visual.particle_effect_handle_, particles, particle_count);
        if (particle_count == 0)
            return true;
        const auto particle_blend = xray::render::r5::r5_particle_blend(
            visual.particle_definition_->shader_name.c_str());
        const bool distorts = xray::render::r5::r5_distortion(
            visual.particle_definition_->shader_name.c_str()).has_value();
        if (!particle_blend && !distorts)
            return true;
        auto material = acquire_world_material("models\\selflight",
            visual.particle_definition_->texture_name.c_str());
        if (!material || !m_impl->device.sampled_image_ready(material->texture()))
            return true;
        Impl::ParticleSubmission submission;
        submission.material = std::move(material);
        if (particle_blend)
            submission.blend = particle_blend->blend;
        submission.distorts = distorts;
        Fbox particle_bounds;
        particle_bounds.invalidate();
        if (particle_count > std::numeric_limits<u32>::max() / 4u)
            return true;
        try
        {
            submission.vertices.reserve(static_cast<std::size_t>(particle_count) * 4u);
            submission.indices.reserve(static_cast<std::size_t>(particle_count) * 6u);
        }
        catch (...)
        {
            return true;
        }
        for (u32 particle_index = 0; particle_index != particle_count; ++particle_index)
        {
            const PAPI::Particle& particle = particles[particle_index];
            Fvector position = {particle.pos.x, particle.pos.y, particle.pos.z};
            if (visual.particle_transform_)
                visual.particle_parent_.transform_tiny(position);
            if (!finite_vector(position) || !std::isfinite(particle.size.x) ||
                !std::isfinite(particle.size.y) || !std::isfinite(particle.rot.x) ||
                !std::isfinite(particle.colorR) || !std::isfinite(particle.colorG) ||
                !std::isfinite(particle.colorB) || !std::isfinite(particle.colorA))
            {
                continue;
            }
            Fvector2 uv_min = {0.f, 0.f};
            Fvector2 uv_max = {1.f, 1.f};
            if (visual.particle_definition_->flags.is(ParticleEffectDefinition::Framed))
            {
                visual.particle_definition_->frame.calculate_texcoords(
                    iFloor(static_cast<float>(particle.frame) / 255.f), uv_min, uv_max);
            }
            float radius_x = particle.size.x * .5f;
            float radius_y = particle.size.y * .5f;
            if (visual.particle_definition_->flags.is(
                    ParticleEffectDefinition::VelocityScale))
            {
                const float speed = particle.vel.magnitude();
                if (!std::isfinite(speed))
                    continue;
                radius_x += speed * visual.particle_definition_->velocity_scale.x;
                radius_y += speed * visual.particle_definition_->velocity_scale.y;
            }
            if (!std::isfinite(radius_x) || !std::isfinite(radius_y))
                continue;
            Fvector axis_top = Device.vCameraTop;
            Fvector axis_right = Device.vCameraRight;
            if (visual.particle_definition_->flags.is(
                    ParticleEffectDefinition::AlignToPath))
            {
                const float speed = particle.vel.magnitude();
                if (speed < EPS_S && visual.particle_definition_->flags.is(
                        ParticleEffectDefinition::WorldAlign))
                {
                    Fmatrix axes;
                    axes.setXYZ(
                        visual.particle_definition_->align_default_rotation);
                    if (visual.particle_transform_)
                        axes.mulA_43(visual.particle_parent_);
                    axis_top = axes.k;
                    axis_right = axes.i;
                }
                else if (speed >= EPS_S &&
                    visual.particle_definition_->flags.is(
                        ParticleEffectDefinition::FaceAlign))
                {
                    Fmatrix axes;
                    axes.identity();
                    axes.k.div(particle.vel, speed);
                    axes.j.set(0.f, 1.f, 0.f);
                    if (_abs(axes.j.dotproduct(axes.k)) > .99f)
                        axes.j.set(0.f, 0.f, 1.f);
                    axes.i.crossproduct(axes.j, axes.k).normalize();
                    axes.j.crossproduct(axes.k, axes.i).normalize();
                    if (visual.particle_transform_)
                        axes.mulA_43(visual.particle_parent_);
                    axis_top = axes.j;
                    axis_right = axes.i;
                }
                else
                {
                    if (speed >= EPS_S)
                        axis_top.div(particle.vel, speed);
                    else
                    {
                        axis_top.setHP(
                            -visual.particle_definition_->align_default_rotation.y,
                            -visual.particle_definition_->align_default_rotation.x);
                    }
                    if (visual.particle_transform_)
                    {
                        Fvector transformed;
                        visual.particle_parent_.transform_dir(
                            transformed, axis_top);
                        axis_top = transformed;
                    }
                    axis_right.crossproduct(
                        axis_top, Device.vCameraDirection).normalize_safe();
                }
            }
            if (!finite_vector(axis_top) || !finite_vector(axis_right))
                continue;
            const float sine = _sin(particle.rot.x);
            const float cosine = _cos(particle.rot.x);
            Fvector horizontal;
            horizontal.x = axis_top.x * radius_x * sine +
                axis_right.x * radius_x * cosine;
            horizontal.y = axis_top.y * radius_x * sine +
                axis_right.y * radius_x * cosine;
            horizontal.z = axis_top.z * radius_x * sine +
                axis_right.z * radius_x * cosine;
            Fvector vertical;
            vertical.x = axis_top.x * radius_y * cosine -
                axis_right.x * radius_y * sine;
            vertical.y = axis_top.y * radius_y * cosine -
                axis_right.y * radius_y * sine;
            vertical.z = axis_top.z * radius_y * cosine -
                axis_right.z * radius_y * sine;
            Fvector lower_left;
            lower_left.add(vertical, horizontal).invert();
            Fvector upper_left;
            upper_left.sub(vertical, horizontal);
            Fvector lower_right;
            lower_right.sub(horizontal, vertical);
            Fvector upper_right;
            upper_right.add(vertical, horizontal);
            const std::array<Fvector, 4> offsets = {
                lower_left, upper_left, lower_right, upper_right};
            bool valid_offsets = std::ranges::all_of(offsets, finite_vector);
            if (!valid_offsets)
                continue;
            const std::array<Fvector2, 4> uvs = {
                Fvector2{uv_min.x, uv_max.y}, Fvector2{uv_min.x, uv_min.y},
                Fvector2{uv_max.x, uv_max.y}, Fvector2{uv_max.x, uv_min.y},
            };
            const u32 color = color_rgba_f(particle.colorR, particle.colorG,
                particle.colorB, particle.colorA);
            const std::size_t vertex_base = submission.vertices.size();
            for (std::size_t corner = 0; corner != 4; ++corner)
            {
                const Fvector vertex_position = Fvector{}.add(position, offsets[corner]);
                if (!finite_vector(vertex_position))
                {
                    valid_offsets = false;
                    break;
                }
                submission.vertices.emplace_back();
                auto& vertex = submission.vertices.back();
                vertex.position = {
                    vertex_position.x, vertex_position.y, vertex_position.z};
                vertex.normal_hemi = color;
                vertex.uv0 = {uvs[corner].x, uvs[corner].y};
                vertex.lod_uv1 = vertex.uv0;
            }
            if (!valid_offsets)
            {
                submission.vertices.resize(vertex_base);
                continue;
            }
            particle_bounds.modify(position);
            submission.indices.push_back(static_cast<u32>(vertex_base + 0u));
            submission.indices.push_back(static_cast<u32>(vertex_base + 1u));
            submission.indices.push_back(static_cast<u32>(vertex_base + 2u));
            submission.indices.push_back(static_cast<u32>(vertex_base + 2u));
            submission.indices.push_back(static_cast<u32>(vertex_base + 1u));
            submission.indices.push_back(static_cast<u32>(vertex_base + 3u));
        }
        if (submission.indices.empty())
            return true;
        // R4 sorts whole effects by the center of their particles, and draws
        // the particles of one effect in simulation order.
        Fvector particle_center;
        particle_bounds.getcenter(particle_center);
        submission.order = {visual.particle_hud_ != FALSE, particle_blend && particle_blend->sorted,
            Device.vCameraPosition.distance_to_sqr(particle_center)};
        try
        {
            m_impl->particle_submissions.push_back(std::move(submission));
        }
        catch (...)
        {
            return true;
        }
        return true;
    }
    if (visual.visual_type() != MT_NORMAL && visual.visual_type() != MT_PROGRESSIVE &&
        visual.visual_type() != MT_TREE_ST && visual.visual_type() != MT_TREE_PM)
    {
        return false;
    }
    bool first_static_visit = true;
    ++m_impl->level_draw_visits;
    if (domain == RenderDomain::World && m_impl->static_collection_active &&
        !m_impl->static_visits.mark(&visual, first_static_visit))
    {
        return false;
    }
    if (!first_static_visit)
    {
        return true;
    }
    if (visual.visual_type() == MT_TREE_ST || visual.visual_type() == MT_TREE_PM)
    {
        if (domain != RenderDomain::World ||
            m_impl->world_queue_size >= m_impl->world_queue.size() ||
            !valid_handle_value(visual.tree_mesh_) || !visual.tree_material_)
        {
            return false;
        }
        GeometrySlice slice = visual.tree_slice_;
        if (visual.visual_type() == MT_TREE_PM)
        {
            if (visual.tree_lods_.empty())
                return false;
            const vis_data& visibility = visual.visibility_data();
            const float ssa = visibility.sphere.R /
                              (Device.vCameraPosition.distance_to_sqr(visibility.sphere.P) + EPS);
            const float lod = xray::render::r5::r4_progressive_lod(ssa, m_impl->tree_lod_start,
                m_impl->tree_lod_end);
            slice = visual.tree_lods_[xray::render::r5::r4_slide_window_index(
                lod, visual.tree_lods_.size())];
        }
        const std::size_t slot = m_impl->world_queue_size;
        WorldSubmission& submission = m_impl->world_queue[slot];
        submission = {};
        submission.mesh = visual.tree_mesh_;
        submission.first_index = slice.first_index;
        submission.index_count = slice.index_count;
        submission.vertex_offset = static_cast<std::int32_t>(slice.first_vertex);
        submission.flags = WorldSubmissionFlags::Tree;
        submission.draw_kind = WorldDrawKind::SampledOpaque;
        submission.material = visual.tree_material_->handle();
        submission.domain = domain;
        Impl::TreeWorldSubmission& tree = m_impl->world_queue_tree[slot];
        tree.transform = visual.tree_transform_;
        std::copy(std::begin(visual.tree_color_scale_), std::end(visual.tree_color_scale_),
            tree.color_scale.begin());
        std::copy(std::begin(visual.tree_color_bias_), std::end(visual.tree_color_bias_),
            tree.color_bias.begin());
        tree.static_tree = visual.tree_static_;
        tree.slice = slice;
        // Level tree OGF bounds are already in level/world space. R4 uses
        // vis.sphere directly for static selection; tree_transform_ applies
        // only to the packed vertex positions consumed by the shader.
        tree.sphere_center = visual.visibility_data().sphere.P;
        tree.sphere_radius = visual.visibility_data().sphere.R;
        m_impl->world_queue_dynamic[slot] = {};
        m_impl->world_queue_is_dynamic[slot] = false;
        m_impl->world_queue_is_level[slot] = m_impl->static_collection_active &&
            (tree.static_tree || (m_impl->tree_wind.x == 0.f && m_impl->tree_wind.z == 0.f));
        m_impl->world_queue_geometry[slot].reset();
        m_impl->world_queue_material[slot] = visual.tree_material_;
        ++m_impl->world_queue_size;
        return true;
    }
    if (visual.geometry() && visual.geometry()->material())
    {
        const std::size_t material_index =
            visual.geometry()->material()->registry_index();
        if (material_index < m_impl->materials.size() &&
            m_impl->materials[material_index].forward_only)
        {
            return true;
        }
    }
    const std::size_t before = m_impl->world_queue_size;
    if (!collect_world_submission(visual, model))
        return false;
    m_impl->world_queue[before].domain = domain;
    m_impl->world_queue_is_level[before] = m_impl->static_collection_active;
    if (domain == RenderDomain::World && valid_handle_value(visual.deferred_static_lmh_mesh_) &&
        visual.geometry() && visual.geometry()->material())
    {
        m_impl->world_queue[before].flags = WorldSubmissionFlags::DeferredStaticLmh;
        m_impl->world_queue[before].deferred_mesh = visual.deferred_static_lmh_mesh_;
        m_impl->world_queue[before].deferred_slice = visual.deferred_static_lmh_slice_;
    }
    return true;
}

bool R5RenderInterface::collect_skeletal_visual(R5RenderVisual& visual, const Matrix4x4& model,
    RenderDomain domain) noexcept
{
    R5SkeletalVisual* skeleton = dynamic_cast<R5SkeletalVisual*>(&visual);
    if (!skeleton || !skeleton->has_skeleton())
        return false;
    skeleton->CalculateBones(m_impl->dynamic_force_exact_bones ? TRUE : FALSE);

    const auto submit_geometry = [&](const R5SkeletalVisual& source_visual)
    {
        for (const auto& source : source_visual.source_geometry())
        {
            if (!skeleton->surface_has_visible_bones(source))
                continue;
            if (m_impl->world_queue_size >= m_impl->world_queue_dynamic.size())
                return false;
            const std::size_t required_vertices = std::visit(
                [](const auto& geometry) { return geometry.vertices.size(); }, source.geometry);
            const std::size_t required_indices = source.indices32.size();
            std::size_t scratch_index = m_impl->skeletal_geometry_scratch.size();
            std::size_t fallback_index = m_impl->skeletal_geometry_scratch.size();
            std::size_t fallback_capacity = 0;
            for (std::size_t index = 0; index < m_impl->skeletal_geometry_scratch.size(); ++index)
            {
                const Impl::DynamicWorldGeometry& candidate =
                    m_impl->skeletal_geometry_scratch[index];
                if (candidate.skeletal_scratch_in_use)
                    continue;
                if (candidate.deferred_vertices.capacity() >= required_vertices &&
                    candidate.indices.capacity() >= required_indices)
                {
                    scratch_index = index;
                    break;
                }
                const std::size_t capacity = candidate.deferred_vertices.capacity() +
                                             candidate.indices.capacity();
                if (fallback_index == m_impl->skeletal_geometry_scratch.size() ||
                    capacity > fallback_capacity)
                {
                    fallback_index = index;
                    fallback_capacity = capacity;
                }
            }
            if (scratch_index == m_impl->skeletal_geometry_scratch.size())
                scratch_index = fallback_index;
            try
            {
                if (scratch_index == m_impl->skeletal_geometry_scratch.size())
                {
                    m_impl->skeletal_geometry_scratch.emplace_back();
                    scratch_index = m_impl->skeletal_geometry_scratch.size() - 1;
                }
            }
            catch (...)
            {
                return false;
            }
            Impl::DynamicWorldGeometry& scratch =
                m_impl->skeletal_geometry_scratch[scratch_index];
            scratch.skeletal_scratch_in_use = true;
            std::vector<VertexDeferredModel> vertices;
            std::vector<std::uint32_t> indices;
            vertices.swap(scratch.deferred_vertices);
            indices.swap(scratch.indices);
            vertices.clear();
            indices.clear();
            // Admission consumes the buffers only on success, so they always go back here.
            const auto omit_surface = [&]() noexcept
            {
                vertices.swap(scratch.deferred_vertices);
                indices.swap(scratch.indices);
                scratch.skeletal_scratch_in_use = false;
                m_impl->report_omission_once("skeletal surface was not admitted",
                    source.shader.c_str(), source.texture.c_str());
            };
            const bool skinned = skeleton->skin_surface_geometry(source, vertices, indices);
            if (!skinned || vertices.empty() || indices.empty())
            {
                omit_surface();
                continue;
            }

            LPCSTR effective_shader = source_visual.shader_override_
                                          ? source_visual.shader_identity_.c_str()
                                          : source.shader.c_str();
            LPCSTR effective_texture = source_visual.texture_override_
                                           ? source_visual.texture_identity_.c_str()
                                           : source.texture.c_str();
            const bool cacheable =
                !source_visual.shader_override_ && !source_visual.texture_override_;
            auto material = cacheable ? source.cached_material
                                      : std::shared_ptr<const SampledOpaqueMaterialRecord>{};
            if (!material)
            {
                material = acquire_world_material(effective_shader, effective_texture);
                if (cacheable && material)
                    source.cached_material = material;
            }
            if (material && m_impl->materials[material->registry_index()].forward_only)
            {
                vertices.swap(scratch.deferred_vertices);
                indices.swap(scratch.indices);
                scratch.skeletal_scratch_in_use = false;
                continue;
            }
            if (material && domain == RenderDomain::World)
            {
                const std::size_t slot = m_impl->world_queue_size;
                if (!collect_deferred_dynamic_world_submission(
                        std::move(vertices), std::move(indices), std::move(material), model))
                {
                    omit_surface();
                    continue;
                }
                m_impl->world_queue_is_skeletal_dynamic[slot] = true;
                m_impl->world_queue_skeletal_scratch_index[slot] = scratch_index;
                continue;
            }

            if (material)
            {
                std::vector<VertexPositionTexcoord> sampled_vertices;
                sampled_vertices.swap(scratch.sampled_vertices);
                try
                {
                    sampled_vertices.resize(vertices.size());
                    for (std::size_t index = 0; index < vertices.size(); ++index)
                    {
                        std::copy_n(vertices[index].position, 3, sampled_vertices[index].position);
                        std::copy_n(vertices[index].texcoord, 2, sampled_vertices[index].texcoord);
                    }
                }
                catch (...)
                {
                    sampled_vertices.swap(scratch.sampled_vertices);
                    omit_surface();
                    continue;
                }
                const std::size_t slot = m_impl->world_queue_size;
                if (!collect_dynamic_world_submission(std::move(sampled_vertices),
                        std::move(indices), std::move(material),
                        model, domain))
                {
                    sampled_vertices.swap(scratch.sampled_vertices);
                    omit_surface();
                    continue;
                }
                // Keep the skinned vertices: the graph draws them in preference
                // to the sampled copy, which carries no normals.
                m_impl->world_queue_dynamic[slot].deferred_vertices = std::move(vertices);
                m_impl->world_queue_is_skeletal_dynamic[slot] = true;
                m_impl->world_queue_skeletal_scratch_index[slot] = scratch_index;
                continue;
            }

            report_material_fallback_once(effective_shader, effective_texture);
            std::vector<VertexPositionColor> fallback_vertices;
            fallback_vertices.swap(scratch.color_vertices);
            try
            {
                fallback_vertices.resize(vertices.size());
                const u32 color = identity_color(effective_shader, effective_texture);
                for (std::size_t index = 0; index < vertices.size(); ++index)
                {
                    std::memcpy(fallback_vertices[index].position, vertices[index].position,
                        sizeof(fallback_vertices[index].position));
                    fallback_vertices[index].color = color;
                }
            }
            catch (...)
            {
                fallback_vertices.swap(scratch.color_vertices);
                omit_surface();
                continue;
            }
            const std::size_t slot = m_impl->world_queue_size;
            if (!collect_dynamic_world_submission(std::move(fallback_vertices), std::move(indices),
                    model, domain))
            {
                fallback_vertices.swap(scratch.color_vertices);
                omit_surface();
                continue;
            }
            vertices.clear();
            m_impl->world_queue_dynamic[slot].deferred_vertices = std::move(vertices);
            m_impl->world_queue_is_skeletal_dynamic[slot] = true;
            m_impl->world_queue_skeletal_scratch_index[slot] = scratch_index;
        }
        return true;
    };

    if (domain == RenderDomain::World)
    {
        try
        {
            const std::lock_guard lock(m_impl->wallmark_mutex);
            skeleton->collect_wallmarks(restore_matrix(model), m_impl->wallmark_batches);
        }
        catch (...)
        {
            m_impl->report_omission_once("wallmarks on a character were not drawn");
        }
    }
    if (!skeleton->source_geometry().empty())
        return submit_geometry(*skeleton);
    if (visual.children_.empty())
        return false;
    for (R5RenderVisual* child : visual.children_)
    {
        const R5SkeletalVisual* skeletal_child = dynamic_cast<const R5SkeletalVisual*>(child);
        if (!skeletal_child || skeletal_child->has_skeleton())
        {
            m_impl->report_omission_once("skeleton has an unusable child visual");
            continue;
        }
        if (!submit_geometry(*skeletal_child))
            return false;
    }
    return true;
}

bool R5RenderInterface::collect_dynamic_world_submission(
    std::vector<VertexPositionColor>&& vertices, std::vector<std::uint32_t>&& indices,
    const Matrix4x4& model, RenderDomain domain) noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting ||
        m_impl->world_queue_size >= m_impl->world_queue.size())
    {
        return false;
    }
    const WorldPipelineHandle pipeline = m_impl->device.bootstrap_world_pipeline();
    const DynamicIndexedDraw validation = xray::render::r5::make_dynamic_indexed_draw(
        vertices.data(), vertices.size(), indices.data(), indices.size(), model, pipeline, domain);
    if (!m_impl->device.validate_dynamic_indexed_draw(validation))
    {
        return false;
    }

    const std::size_t slot = m_impl->world_queue_size;
    try
    {
        m_impl->world_queue_dynamic[slot].color_vertices = std::move(vertices);
        m_impl->world_queue_dynamic[slot].indices = std::move(indices);
    }
    catch (...)
    {
        m_impl->world_queue_dynamic[slot] = {};
        return false;
    }
    m_impl->world_queue[slot].pipeline = pipeline;
    m_impl->world_queue[slot].model = model;
    m_impl->world_queue[slot].index_count =
        static_cast<std::uint32_t>(m_impl->world_queue_dynamic[slot].indices.size());
    m_impl->world_queue[slot].draw_kind = WorldDrawKind::PositionColor;
    m_impl->world_queue[slot].topology = WorldTopology::TriangleList;
    m_impl->world_queue[slot].domain = domain;
    m_impl->world_queue_is_dynamic[slot] = true;
    m_impl->world_queue_is_level[slot] = false;
    m_impl->world_queue_is_skeletal_dynamic[slot] = false;
    m_impl->world_queue_skeletal_scratch_index[slot] = m_impl->skeletal_geometry_scratch.size();
    ++m_impl->world_queue_size;
    return true;
}

bool R5RenderInterface::collect_dynamic_world_submission(
    std::vector<VertexPositionTexcoord>&& vertices, std::vector<std::uint32_t>&& indices,
    std::shared_ptr<const SampledOpaqueMaterialRecord> material, const Matrix4x4& model,
    RenderDomain domain) noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting ||
        m_impl->world_queue_size >= m_impl->world_queue.size() || !material)
    {
        return false;
    }
    const std::size_t material_index = material->registry_index();
    if (material_index >= m_impl->materials.size() ||
        m_impl->materials[material_index].record.get() != material.get() ||
        m_impl->materials[material_index].release_requested ||
        material->owner() != m_impl->owner_token)
    {
        return false;
    }
    const DynamicIndexedDraw validation = xray::render::r5::make_dynamic_indexed_draw(
        vertices.data(), vertices.size(), indices.data(), indices.size(), model,
        material->pipeline(), material->handle(), domain);
    if (!m_impl->device.validate_dynamic_indexed_draw(validation))
    {
        return false;
    }

    const std::size_t slot = m_impl->world_queue_size;
    try
    {
        m_impl->world_queue_dynamic[slot].sampled_vertices = std::move(vertices);
        m_impl->world_queue_dynamic[slot].indices = std::move(indices);
    }
    catch (...)
    {
        m_impl->world_queue_dynamic[slot] = {};
        return false;
    }
    m_impl->world_queue[slot].pipeline = material->pipeline();
    m_impl->world_queue[slot].model = model;
    m_impl->world_queue[slot].index_count =
        static_cast<std::uint32_t>(m_impl->world_queue_dynamic[slot].indices.size());
    m_impl->world_queue[slot].draw_kind = WorldDrawKind::SampledOpaque;
    m_impl->world_queue[slot].topology = WorldTopology::TriangleList;
    m_impl->world_queue[slot].material = material->handle();
    m_impl->world_queue[slot].domain = domain;
    m_impl->world_queue_material[slot] = std::move(material);
    m_impl->world_queue_is_dynamic[slot] = true;
    m_impl->world_queue_is_level[slot] = false;
    m_impl->world_queue_is_skeletal_dynamic[slot] = false;
    m_impl->world_queue_skeletal_scratch_index[slot] = m_impl->skeletal_geometry_scratch.size();
    ++m_impl->world_queue_size;
    return true;
}

bool R5RenderInterface::collect_deferred_dynamic_world_submission(
    std::vector<VertexDeferredModel>&& vertices, std::vector<std::uint32_t>&& indices,
    std::shared_ptr<const SampledOpaqueMaterialRecord> material, const Matrix4x4& model) noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting ||
        m_impl->world_queue_size >= m_impl->world_queue.size() || !material || vertices.empty() ||
        indices.empty())
    {
        return false;
    }
    const std::size_t material_index = material->registry_index();
    if (material_index >= m_impl->materials.size() ||
        m_impl->materials[material_index].record.get() != material.get() ||
        m_impl->materials[material_index].release_requested ||
        material->owner() != m_impl->owner_token)
    {
        return false;
    }

    const std::size_t slot = m_impl->world_queue_size;
    try
    {
        m_impl->world_queue_dynamic[slot].deferred_vertices = std::move(vertices);
        m_impl->world_queue_dynamic[slot].indices = std::move(indices);
    }
    catch (...)
    {
        m_impl->world_queue_dynamic[slot] = {};
        return false;
    }
    m_impl->world_queue[slot].model = model;
    m_impl->world_queue[slot].index_count =
        static_cast<std::uint32_t>(m_impl->world_queue_dynamic[slot].indices.size());
    m_impl->world_queue[slot].draw_kind = WorldDrawKind::SampledOpaque;
    m_impl->world_queue[slot].topology = WorldTopology::TriangleList;
    m_impl->world_queue[slot].material = material->handle();
    m_impl->world_queue[slot].domain = RenderDomain::World;
    m_impl->world_queue[slot].flags = WorldSubmissionFlags::DeferredDynamic;
    m_impl->world_queue_material[slot] = std::move(material);
    m_impl->world_queue_is_dynamic[slot] = true;
    m_impl->world_queue_is_level[slot] = false;
    m_impl->world_queue_is_skeletal_dynamic[slot] = false;
    m_impl->world_queue_skeletal_scratch_index[slot] = m_impl->skeletal_geometry_scratch.size();
    ++m_impl->world_queue_size;
    return true;
}

bool R5RenderInterface::collect_world_submission(const R5RenderVisual& visual,
    const Matrix4x4& model) noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting)
        return false;
    if (m_impl->world_queue_size >= m_impl->world_queue.size() ||
        !visual.belongs_to(*this, m_impl->owner_token))
    {
        return false;
    }

    const auto& geometry = visual.geometry();
    Impl::GeometryEntry* entry = nullptr;
    if (geometry && geometry->registry_index() < m_impl->geometries.size())
    {
        Impl::GeometryEntry& candidate = m_impl->geometries[geometry->registry_index()];
        if (candidate.record.get() == geometry.get())
            entry = &candidate;
    }
    if (!entry || entry->pending_release || entry->mesh_index >= m_impl->meshes.size() ||
        m_impl->meshes[entry->mesh_index].handle != geometry->mesh() ||
        m_impl->meshes[entry->mesh_index].release_requested)
    {
        return false;
    }
    if (geometry->draw_kind() == WorldDrawKind::SampledOpaque)
    {
        const auto& material = geometry->material();
        const std::size_t material_index =
            material ? material->registry_index() : m_impl->materials.size();
        if (material_index >= m_impl->materials.size() ||
            m_impl->materials[material_index].record.get() != material.get() ||
            material->owner() != m_impl->owner_token ||
            material->handle().owner != material->texture().owner ||
            material->pipeline().owner != material->texture().owner ||
            material->handle() != geometry->material_handle() ||
            material->pipeline() != geometry->pipeline() ||
            !valid(validate_world_material_contract(geometry->draw_kind(), geometry->topology(),
                geometry->material_handle())))
        {
            return false;
        }
    }
    else if (geometry->material())
    {
        return false;
    }

    const GeometrySlice& slice = geometry->slice();
    const WorldSubmission submission = {geometry->mesh(),
        geometry->pipeline(),
        model,
        slice.first_index,
        slice.index_count,
        static_cast<std::int32_t>(slice.first_vertex),
        WorldSubmissionFlags::None,
        geometry->draw_kind(),
        geometry->topology(),
        geometry->material_handle()};
    if (!valid(validate_world_submission(submission)) ||
        !valid(xray::render::r5::validate_geometry_bounds(geometry->bounds())))
    {
        return false;
    }

    m_impl->world_queue[m_impl->world_queue_size] = submission;
    m_impl->world_queue_dynamic[m_impl->world_queue_size] = {};
    m_impl->world_queue_is_dynamic[m_impl->world_queue_size] = false;
    m_impl->world_queue_geometry[m_impl->world_queue_size] = geometry;
    m_impl->world_queue_material[m_impl->world_queue_size] = geometry->material();
    ++m_impl->world_queue_size;
    return true;
}

void R5RenderInterface::fail_world_collection() noexcept
{
    if (m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        m_impl->world_collection_failed = true;
}

bool R5RenderInterface::seal_world_queue() noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting ||
        m_impl->world_collection_failed || !m_impl->device.recording_active())
    {
        return false;
    }
    m_impl->world_queue_phase = WorldQueuePhase::Sealed;
    return true;
}

bool R5RenderInterface::abort_world_queue() noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting)
        return false;
    for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
    {
        m_impl->world_queue[index] = {};
        m_impl->world_queue_tree[index] = {};
        Impl::DynamicWorldGeometry& dynamic = m_impl->world_queue_dynamic[index];
        const std::size_t scratch_index = m_impl->world_queue_skeletal_scratch_index[index];
        if (m_impl->world_queue_is_skeletal_dynamic[index] &&
            scratch_index < m_impl->skeletal_geometry_scratch.size())
        {
            Impl::DynamicWorldGeometry& scratch =
                m_impl->skeletal_geometry_scratch[scratch_index];
            scratch.color_vertices = std::move(dynamic.color_vertices);
            scratch.sampled_vertices = std::move(dynamic.sampled_vertices);
            scratch.deferred_vertices = std::move(dynamic.deferred_vertices);
            scratch.indices = std::move(dynamic.indices);
            scratch.skeletal_scratch_in_use = false;
        }
        else
        {
            dynamic.color_vertices.clear();
            dynamic.sampled_vertices.clear();
            dynamic.deferred_vertices.clear();
            dynamic.indices.clear();
        }
        m_impl->world_queue_is_dynamic[index] = false;
        m_impl->world_queue_is_level[index] = false;
        m_impl->world_queue_is_skeletal_dynamic[index] = false;
        m_impl->world_queue_skeletal_scratch_index[index] =
            m_impl->skeletal_geometry_scratch.size();
        m_impl->world_queue_geometry[index].reset();
        m_impl->world_queue_material[index].reset();
    }
    m_impl->world_queue_size = 0;
    m_impl->world_queue_lods.clear();
    m_impl->particle_submissions.clear();
    m_impl->wallmark_batches.clear();
    m_impl->world_collection_failed = false;
    m_impl->hud_collection_active = false;
    m_impl->hud = FALSE;
    m_impl->camera_attached = FALSE;
    m_impl->invisible = FALSE;
    m_impl->world_queue_phase = WorldQueuePhase::Consumed;
    return m_impl->collect_released_resources();
}

bool R5RenderInterface::consume_world_queue() noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Sealed)
        return false;
    for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
    {
        m_impl->world_queue[index] = {};
        m_impl->world_queue_tree[index] = {};
        Impl::DynamicWorldGeometry& dynamic = m_impl->world_queue_dynamic[index];
        const std::size_t scratch_index = m_impl->world_queue_skeletal_scratch_index[index];
        if (m_impl->world_queue_is_skeletal_dynamic[index] &&
            scratch_index < m_impl->skeletal_geometry_scratch.size())
        {
            Impl::DynamicWorldGeometry& scratch =
                m_impl->skeletal_geometry_scratch[scratch_index];
            scratch.color_vertices = std::move(dynamic.color_vertices);
            scratch.sampled_vertices = std::move(dynamic.sampled_vertices);
            scratch.deferred_vertices = std::move(dynamic.deferred_vertices);
            scratch.indices = std::move(dynamic.indices);
            scratch.skeletal_scratch_in_use = false;
        }
        else
        {
            dynamic.color_vertices.clear();
            dynamic.sampled_vertices.clear();
            dynamic.deferred_vertices.clear();
            dynamic.indices.clear();
        }
        m_impl->world_queue_is_dynamic[index] = false;
        m_impl->world_queue_is_level[index] = false;
        m_impl->world_queue_is_skeletal_dynamic[index] = false;
        m_impl->world_queue_skeletal_scratch_index[index] =
            m_impl->skeletal_geometry_scratch.size();
        m_impl->world_queue_geometry[index].reset();
        m_impl->world_queue_material[index].reset();
    }
    m_impl->world_queue_size = 0;
    m_impl->world_queue_lods.clear();
    m_impl->particle_submissions.clear();
    m_impl->wallmark_batches.clear();
    m_impl->world_collection_failed = false;
    m_impl->hud_collection_active = false;
    m_impl->hud = FALSE;
    m_impl->camera_attached = FALSE;
    m_impl->invisible = FALSE;
    m_impl->world_queue_phase = WorldQueuePhase::Consumed;
    return m_impl->collect_released_resources();
}
