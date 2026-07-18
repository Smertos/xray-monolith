#include "../../xrEngine/stdafx.h"
#include "R5RenderInterface.h"

#include "R5ControlledRenderable.h"
#include "R5DdsImage.h"
#include "R5DrawPacket.h"
#include "R5RenderDeviceRender.h"

#include "../../xrCDB/Frustum.h"
#include "../../xrCDB/ISpatial.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
using xray::render::r5::GeometryOwnerToken;
using xray::render::r5::GeometryRecord;
using xray::render::r5::IndexedDraw;
using xray::render::r5::GeometrySlice;
using xray::render::r5::MainPassCompatibility;
using xray::render::r5::Matrix4x4;
using xray::render::r5::MeshHandle;
using xray::render::r5::StaticMeshData;
using xray::render::r5::TextureHandle;
using xray::render::r5::VertexPositionColor;
using xray::render::r5::VertexPositionTexcoord;
using xray::render::r5::WorldPipelineCompatibility;
using xray::render::r5::WorldPipelineHandle;
using xray::render::r5::WorldQueuePhase;
using xray::render::r5::WorldSubmission;
using xray::render::r5::WorldSubmissionFlags;
using xray::render::r5::valid;
using xray::render::r5::valid_handle_value;
using xray::render::r5::valid_owner_token;
using xray::render::r5::validate_world_submission;

constexpr std::size_t world_queue_capacity = 4096;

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
    PendingMeshOwner(R5RenderDeviceRender& device, MeshHandle mesh, MeshHandle& published_mesh) noexcept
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
    {{-0.5f, -0.5f, -0.5f}, red}, {{-0.5f, 0.5f, -0.5f}, red},
    {{0.5f, 0.5f, -0.5f}, red}, {{0.5f, -0.5f, -0.5f}, red},
    {{-0.5f, -0.5f, 0.5f}, green}, {{0.5f, -0.5f, 0.5f}, green},
    {{0.5f, 0.5f, 0.5f}, green}, {{-0.5f, 0.5f, 0.5f}, green},
    {{-0.5f, -0.5f, -0.5f}, blue}, {{-0.5f, -0.5f, 0.5f}, blue},
    {{-0.5f, 0.5f, 0.5f}, blue}, {{-0.5f, 0.5f, -0.5f}, blue},
    {{0.5f, -0.5f, -0.5f}, yellow}, {{0.5f, 0.5f, -0.5f}, yellow},
    {{0.5f, 0.5f, 0.5f}, yellow}, {{0.5f, -0.5f, 0.5f}, yellow},
    {{-0.5f, -0.5f, -0.5f}, magenta}, {{0.5f, -0.5f, -0.5f}, magenta},
    {{0.5f, -0.5f, 0.5f}, magenta}, {{-0.5f, -0.5f, 0.5f}, magenta},
    {{-0.5f, 0.5f, -0.5f}, cyan}, {{-0.5f, 0.5f, 0.5f}, cyan},
    {{0.5f, 0.5f, 0.5f}, cyan}, {{0.5f, 0.5f, -0.5f}, cyan},
}};

constexpr std::array<std::uint16_t, 36> cube_indices = {{
    0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7,
    8, 9, 10, 8, 10, 11, 0, 1, 2, 0, 2, 3,
    4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11,
}};

constexpr GeometrySlice cube_primary_slice = { 0, 12, 0, 18 };
constexpr GeometrySlice cube_secondary_slice = { 12, 12, 18, 18 };

constexpr xray::render::r5::GeometryBounds cube_bounds = {
    { 0.f, 0.f, 0.f }, 0.8660254f,
    { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f }
};

constexpr std::array<VertexPositionTexcoord, 4> sampled_quad_vertices = {{
    {{-0.5f, -0.5f, 0.f}, {0.f, 1.f}},
    {{-0.5f, 0.5f, 0.f}, {0.f, 0.f}},
    {{0.5f, 0.5f, 0.f}, {1.f, 0.f}},
    {{0.5f, -0.5f, 0.f}, {1.f, 1.f}},
}};
constexpr std::array<std::uint16_t, 6> sampled_quad_indices = {{ 0, 1, 2, 0, 2, 3 }};
constexpr GeometrySlice sampled_quad_slice = { 0, 4, 0, 6 };
constexpr xray::render::r5::GeometryBounds sampled_quad_bounds = {
    { 0.f, 0.f, 0.f }, 0.7071068f,
    { -0.5f, -0.5f, 0.f }, { 0.5f, 0.5f, 0.f }
};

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

Matrix4x4 to_vulkan_mvp(const Matrix4x4& model, const Fmatrix& view, const Fmatrix& projection) noexcept
{
    Fmatrix model_view;
    model_view.mul(view, restore_matrix(model));

    Fmatrix engine_mvp;
    engine_mvp.mul(projection, model_view);

    Matrix4x4 result = snapshot_matrix(engine_mvp);
    result.elements[1] = -result.elements[1];
    result.elements[5] = -result.elements[5];
    result.elements[9] = -result.elements[9];
    result.elements[13] = -result.elements[13];
    return result;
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
    struct MeshEntry
    {
        MeshHandle handle;
        std::size_t geometry_count = 0;
        bool release_requested = false;
    };

    struct MaterialEntry
    {
        std::shared_ptr<const SampledOpaqueMaterialRecord> record;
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

    explicit Impl(R5RenderDeviceRender& render_device) : device(render_device)
    {
        model.identity();
        view.identity();
        projection.identity();
        queued_view.identity();
        queued_projection.identity();
        previous_view.identity();
        previous_projection.identity();
    }

    bool owns_visual_address(const R5RenderVisual* visual) const noexcept
    {
        if (!visual)
            return false;
        for (const auto& owned : visuals)
        {
            if (owned.get() == visual)
                return true;
        }
        return false;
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
            (!materials[entry->material_index].record || materials[entry->material_index].geometry_count == 0 ||
                entry->record->material().get() != materials[entry->material_index].record.get()))
        {
            return false;
        }

        --meshes[entry->mesh_index].geometry_count;
        if (entry->material_index < materials.size())
        {
            --materials[entry->material_index].geometry_count;
            // Backend material/texture destruction is centralized in
            // destroy_released_materials() after all strong geometry/queue references are gone.
        }
        *entry = {};
        return true;
    }

    bool release_unused_geometries() noexcept
    {
        for (auto& entry : geometries)
        {
            if (!entry.record || !entry.pending_release || entry.visual_count != 0 ||
                queued_geometry(entry.record.get()))
            {
                continue;
            }
            if (entry.mesh_index >= meshes.size() || meshes[entry.mesh_index].handle != entry.record->mesh() ||
                meshes[entry.mesh_index].geometry_count == 0)
            {
                return false;
            }
            if (entry.material_index < materials.size() &&
                (!materials[entry.material_index].record || materials[entry.material_index].geometry_count == 0 ||
                    entry.record->material().get() != materials[entry.material_index].record.get()))
            {
                return false;
            }

            --meshes[entry.mesh_index].geometry_count;
            if (entry.material_index < materials.size())
            {
                --materials[entry.material_index].geometry_count;
                // Keep the final frontend record alive until destroy_released_materials()
                // releases the backend retain and destroys the material and texture.
            }
            entry = {};
        }
        return true;
    }

    bool destroy_released_materials() noexcept
    {
        for (auto& material : materials)
        {
            if (!material.record || !material.release_requested || material.geometry_count != 0 ||
                material.record.use_count() != 1)
            {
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
            if (!device.destroy_sampled_image(material.record->texture()))
                return false;
            material = {};
        }
        return true;
    }

    bool destroy_released_meshes() noexcept
    {
        for (auto& mesh : meshes)
        {
            if (!valid_handle_value(mesh.handle) || !mesh.release_requested || mesh.geometry_count != 0)
                continue;
            const MeshHandle handle = mesh.handle;
            if (!device.destroy_mesh(handle))
                return false;
            mesh = {};
        }
        return true;
    }

    bool collect_released_resources() noexcept
    {
        if (!release_unused_geometries())
            return false;
        if (device.recording_active())
            return true;
        if (!destroy_released_materials())
            return false;
        return destroy_released_meshes();
    }

    R5RenderDeviceRender& device;
    Fmatrix model;
    Fmatrix view;
    Fmatrix projection;
    Fmatrix queued_view;
    Fmatrix queued_projection;
    Fmatrix previous_view;
    Fmatrix previous_projection;
    std::array<WorldSubmission, world_queue_capacity> world_queue = {};
    std::array<std::shared_ptr<const GeometryRecord>, world_queue_capacity> world_queue_geometry = {};
    std::array<std::shared_ptr<const SampledOpaqueMaterialRecord>, world_queue_capacity> world_queue_material = {};
    std::array<std::unique_ptr<R5RenderVisual>, world_queue_capacity> visuals = {};
    std::array<GeometryEntry, world_queue_capacity> geometries = {};
    std::array<MaterialEntry, world_queue_capacity> materials = {};
    std::array<MeshEntry, world_queue_capacity> meshes = {};
    std::size_t world_queue_size = 0;
    WorldQueuePhase world_queue_phase = WorldQueuePhase::Idle;
    bool world_collection_failed = false;
    GeometryOwnerToken owner_token;
    R5RenderVisual* bootstrap_visual = nullptr;
    R5RenderVisual* bootstrap_visual_secondary = nullptr;
    std::array<std::unique_ptr<R5ControlledRenderable>, 2> controlled_renderables = {};
    ISpatial_DB* spatial_space = nullptr;
    bool controlled_scene_ready = false;
    bool sampled_bootstrap_installed = false;
    BOOL hud = FALSE;
    BOOL camera_attached = FALSE;
    BOOL invisible = FALSE;
    bool created = false;
};

R5RenderInterface::R5RenderInterface(R5RenderDeviceRender& device) : m_impl(std::make_unique<Impl>(device))
{
    m_impl->owner_token.identity = allocate_geometry_owner_identity();
    m_impl->owner_token.generation = 1;
    hud_loading = false;
    m_skinning = -1;
    m_MSAASample = -1;
    View = &ViewBase;
}

R5RenderInterface::~R5RenderInterface()
{
    destroy();
}

IRender_interface::GenerationLevel R5RenderInterface::get_generation()
{
    unsupported("get_generation");
    return GENERATION_forcedword;
}

bool R5RenderInterface::is_sun_static() { return false; }

DWORD R5RenderInterface::get_dx_level()
{
    unsupported("get_dx_level");
    return 0;
}

void R5RenderInterface::create()
{
    if (m_impl->created)
        return;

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
    auto primary_geometry = create_geometry_record(cube_mesh, pipeline, cube_primary_slice, cube_bounds);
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

    auto secondary_geometry = create_geometry_record(cube_mesh, pipeline, cube_secondary_slice, cube_bounds);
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

    R_ASSERT2(!g_SpatialSpace && !g_SpatialSpacePhysic,
        "R5 bounded startup requires exclusive ownership of the render spatial database");
    if (g_SpatialSpace || g_SpatialSpacePhysic)
    {
        destroy();
        return;
    }

    ISpatial_DB* spatial_space = xr_new<ISpatial_DB>();
    R_ASSERT2(spatial_space, "R5 render spatial database allocation failed");
    if (!spatial_space)
    {
        destroy();
        return;
    }
    Fbox spatial_bounds;
    spatial_bounds.set(-1024.f, -1024.f, -1024.f, 1024.f, 1024.f, 1024.f);
    spatial_space->initialize(spatial_bounds);
    m_impl->spatial_space = spatial_space;
    g_SpatialSpace = spatial_space;

    Fmatrix pitch;
    pitch.rotateX(17.f * PI / 180.f);
    Fmatrix yaw;
    yaw.rotateY(28.f * PI / 180.f);
    Fmatrix primary_transform;
    primary_transform.mul_43(yaw, pitch);
    primary_transform.c.set(0.f, 0.f, 2.5f);
    Fmatrix secondary_transform = primary_transform;
    secondary_transform.c.add(1.25f, 0.f, 0.f);

    try
    {
        m_impl->controlled_renderables[0] = std::make_unique<R5ControlledRenderable>(
            *this, *spatial_space, *m_impl->bootstrap_visual, primary_transform, 0);
        m_impl->controlled_renderables[1] = std::make_unique<R5ControlledRenderable>(
            *this, *spatial_space, *m_impl->bootstrap_visual_secondary, secondary_transform, 1);
    }
    catch (...)
    {
        destroy();
        return;
    }

    for (const auto& producer : m_impl->controlled_renderables)
    {
        if (!producer || !producer->valid())
        {
            destroy();
            return;
        }
        producer->spatial_register();
        if (!producer->spatial.node_ptr)
        {
            destroy();
            return;
        }
    }

    m_impl->controlled_scene_ready = true;
    m_impl->created = true;
}

void R5RenderInterface::destroy()
{
    if (!m_impl)
        return;

    for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
    {
        m_impl->world_queue[index] = {};
        m_impl->world_queue_geometry[index].reset();
        m_impl->world_queue_material[index].reset();
    }
    m_impl->world_queue_size = 0;
    m_impl->world_queue_phase = WorldQueuePhase::Idle;
    m_impl->world_collection_failed = false;
    m_impl->controlled_scene_ready = false;
    m_impl->sampled_bootstrap_installed = false;
    for (auto& producer : m_impl->controlled_renderables)
        producer.reset();
    if (m_impl->spatial_space)
    {
        const bool spatial_space_published = g_SpatialSpace == m_impl->spatial_space;
        R_ASSERT2(spatial_space_published,
            "R5 render spatial database ownership changed before teardown");
        R_ASSERT2(!g_SpatialSpacePhysic,
            "R5 bounded teardown must not own a physics spatial database");
        ISpatial_DB* spatial_space = m_impl->spatial_space;
        m_impl->spatial_space = nullptr;
        xr_delete(spatial_space);
        if (spatial_space_published)
            g_SpatialSpace = nullptr;
    }
    m_impl->bootstrap_visual = nullptr;
    m_impl->bootstrap_visual_secondary = nullptr;
    for (auto& owned : m_impl->visuals)
    {
        if (!owned)
            continue;
        R5RenderVisual* visual = owned.get();
        const bool destroyed = destroy_visual(visual);
        R_ASSERT2(destroyed, "R5 visual destruction failed");
    }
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

    const bool resources_destroyed = m_impl->collect_released_resources();
    R_ASSERT2(resources_destroyed, "R5 geometry or mesh destruction failed");
}

void R5RenderInterface::reset_begin() {}
void R5RenderInterface::reset_end() {}
void R5RenderInterface::level_Load(IReader*) { unsupported("level_Load"); }
void R5RenderInterface::level_Unload() {}

HRESULT R5RenderInterface::shader_compile(LPCSTR, DWORD const*, UINT, LPCSTR, LPCSTR, DWORD, void*& result)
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

IRender_Sector* R5RenderInterface::getSector(int)
{
    unsupported("sectors");
    return nullptr;
}
IRenderVisual* R5RenderInterface::getVisual(int) { return nullptr; }
IRender_Sector* R5RenderInterface::detectSector(const Fvector&)
{
    unsupported("sector detection");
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
    if (value && m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        fail_world_collection();
}
BOOL R5RenderInterface::get_HUD() { return m_impl->hud; }
void R5RenderInterface::set_CamAttached(BOOL value)
{
    m_impl->camera_attached = value;
    if (value && m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        fail_world_collection();
}
BOOL R5RenderInterface::get_CamAttached() { return m_impl->camera_attached; }
void R5RenderInterface::set_Invisible(BOOL value)
{
    m_impl->invisible = value;
    if (value && m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        fail_world_collection();
}
void R5RenderInterface::flush() {}
void R5RenderInterface::set_Object(IRenderable* object)
{
    if (object && m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        fail_world_collection();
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
    if (!visual || m_impl->hud || m_impl->camera_attached || m_impl->invisible)
    {
        m_impl->world_collection_failed = true;
        return;
    }

    R5RenderVisual* owned_visual = nullptr;
    for (const auto& candidate : m_impl->visuals)
    {
        if (static_cast<IRenderVisual*>(candidate.get()) == visual)
        {
            owned_visual = candidate.get();
            break;
        }
    }
    if (!owned_visual || owned_visual->getType() != MT_NORMAL)
    {
        m_impl->world_collection_failed = true;
        return;
    }

    const bool collected = collect_world_submission(*owned_visual, snapshot_matrix(m_impl->model));
    m_impl->world_collection_failed = m_impl->world_collection_failed || !collected;
    R_ASSERT2(collected, "R5 world submission admission failed");
}

void R5RenderInterface::add_Geometry(IRenderVisual* visual)
{
    add_Visual(visual);
}
void R5RenderInterface::add_StaticWallmark(const wm_shader&, const Fvector&, float, CDB::TRI*, Fvector*)
{
    unsupported("add_StaticWallmark");
}
void R5RenderInterface::add_StaticWallmark(IWallMarkArray*, const Fvector&, float, CDB::TRI*, Fvector*, float,
    bool, bool)
{
    unsupported("add_StaticWallmark");
}
void R5RenderInterface::add_StaticWallmark(IWallMarkArray*, const Fvector&, float, CDB::TRI*, Fvector*, float,
    bool, float)
{
    unsupported("add_StaticWallmark");
}
void R5RenderInterface::clear_static_wallmarks() {}
void R5RenderInterface::add_SkeletonWallmark(const Fmatrix*, IKinematics*, IWallMarkArray*, const Fvector&,
    const Fvector&, float, float, bool)
{
    unsupported("add_SkeletonWallmark");
}

IRender_ObjectSpecific* R5RenderInterface::ros_create(IRenderable*)
{
    unsupported("ros_create");
    return nullptr;
}

void R5RenderInterface::ros_destroy(IRender_ObjectSpecific*& object)
{
    if (object)
        unsupported("ros_destroy");
    object = nullptr;
}

IRender_Light* R5RenderInterface::light_create()
{
    unsupported("light_create");
    return nullptr;
}

IRender_Glow* R5RenderInterface::glow_create()
{
    unsupported("glow_create");
    return nullptr;
}

IRenderVisual* R5RenderInterface::model_CreateParticles(LPCSTR)
{
    unsupported("model_CreateParticles");
    return nullptr;
}

IRenderVisual* R5RenderInterface::model_Create(LPCSTR, IReader*)
{
    unsupported("model_Create");
    return nullptr;
}

IRenderVisual* R5RenderInterface::model_CreateChild(LPCSTR, IReader*)
{
    unsupported("model_CreateChild");
    return nullptr;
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

void R5RenderInterface::model_Delete(IRenderVisual*& visual, BOOL)
{
    if (!visual)
        return;

    for (const auto& candidate : m_impl->visuals)
    {
        if (static_cast<IRenderVisual*>(candidate.get()) != visual)
            continue;

        R5RenderVisual* owned_visual = candidate.get();
        const bool destroyed = destroy_visual(owned_visual);
        if (!owned_visual)
            visual = nullptr;
        R_ASSERT2(destroyed, "R5 model visual destruction failed");
        return;
    }
}

void R5RenderInterface::model_Logging(BOOL) {}
void R5RenderInterface::models_Prefetch() {}
void R5RenderInterface::models_PrefetchOne(LPCSTR, bool) { unsupported("models_PrefetchOne"); }
void R5RenderInterface::models_Clear(BOOL) {}
bool R5RenderInterface::models_Exists(LPCSTR) { return false; }
void R5RenderInterface::TakeScreenshot(LPCSTR, Fvector2, DxEncoding) { unsupported("TakeScreenshot"); }
BOOL R5RenderInterface::occ_visible(vis_data&)
{
    unsupported("HOM visibility");
    return FALSE;
}
BOOL R5RenderInterface::occ_visible(Fbox&)
{
    unsupported("HOM visibility");
    return FALSE;
}
BOOL R5RenderInterface::occ_visible(sPoly&)
{
    unsupported("HOM visibility");
    return FALSE;
}

void R5RenderInterface::Calculate()
{
    const bool controlled_scene_ready = m_impl->created && m_impl->controlled_scene_ready &&
        m_impl->spatial_space && g_SpatialSpace == m_impl->spatial_space && !g_SpatialSpacePhysic &&
        m_impl->bootstrap_visual && m_impl->bootstrap_visual_secondary &&
        m_impl->controlled_renderables[0] && m_impl->controlled_renderables[1];
    if (!controlled_scene_ready || !m_impl->device.recording_active())
    {
        bool discarded = true;
        if (m_impl->world_queue_phase == WorldQueuePhase::Collecting)
            discarded = abort_world_queue();
        else if (m_impl->world_queue_phase == WorldQueuePhase::Sealed)
            discarded = consume_world_queue();
        R_ASSERT2(discarded, "R5 inactive or incomplete controlled-scene queue discard failed");
        return;
    }

    bool stale_queue_discarded = true;
    if (m_impl->world_queue_phase == WorldQueuePhase::Collecting)
        stale_queue_discarded = abort_world_queue();
    else if (m_impl->world_queue_phase == WorldQueuePhase::Sealed)
        stale_queue_discarded = consume_world_queue();
    R_ASSERT2(stale_queue_discarded, "R5 stale controlled world queue discard failed");
    if (!stale_queue_discarded)
        return;

    const Fmatrix view_snapshot = m_impl->view;
    const Fmatrix projection_snapshot = m_impl->projection;
    Fmatrix full_transform;
    full_transform.mul(projection_snapshot, view_snapshot);
    CFrustum frustum;
    frustum.CreateFromMatrix(full_transform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);

    Fmatrix camera_to_world;
    camera_to_world.invert(view_snapshot);
    const Fvector camera_position = camera_to_world.c;

    if (!reset_world_queue())
        return;
    m_impl->queued_view = view_snapshot;
    m_impl->queued_projection = projection_snapshot;

    xr_vector<ISpatial*> spatial_results;
    m_impl->spatial_space->q_frustum(spatial_results, 0, STYPE_RENDERABLE, frustum);

    struct AdmittedRenderable
    {
        R5ControlledRenderable* producer = nullptr;
        IRenderable* renderable = nullptr;
        float distance_squared = 0.f;
    };
    std::vector<AdmittedRenderable> admitted;
    admitted.reserve(spatial_results.size());

    bool collection_valid = spatial_results.size() <= m_impl->controlled_renderables.size() &&
        !m_impl->hud && !m_impl->camera_attached && !m_impl->invisible;
    std::array<bool, 2> producer_seen = {};
    for (ISpatial* spatial : spatial_results)
    {
        R5ControlledRenderable* producer = nullptr;
        std::size_t producer_index = m_impl->controlled_renderables.size();
        for (std::size_t index = 0; index < m_impl->controlled_renderables.size(); ++index)
        {
            if (m_impl->controlled_renderables[index].get() == spatial)
            {
                producer = m_impl->controlled_renderables[index].get();
                producer_index = index;
                break;
            }
        }
        IRenderable* renderable = spatial ? spatial->dcast_Renderable() : nullptr;
        if (!producer || producer_index >= producer_seen.size() || producer_seen[producer_index] ||
            !renderable || renderable != producer || !producer->valid())
        {
            collection_valid = false;
            break;
        }
        producer_seen[producer_index] = true;
        admitted.push_back({ producer, renderable,
            camera_position.distance_to_sqr(producer->spatial.sphere.P) });
    }
    std::sort(admitted.begin(), admitted.end(), [](const AdmittedRenderable& left,
        const AdmittedRenderable& right) {
        if (left.distance_squared != right.distance_squared)
            return left.distance_squared < right.distance_squared;
        return left.producer->ordinal() < right.producer->ordinal();
    });

    if (!collection_valid)
    {
        fail_world_collection();
        const bool aborted = abort_world_queue();
        R_ASSERT2(aborted, "R5 controlled spatial collection validation abort failed");
        return;
    }

    for (const AdmittedRenderable& entry : admitted)
    {
        const std::size_t queue_size_before_callback = m_impl->world_queue_size;
        entry.renderable->renderable_Render();
        if (m_impl->world_collection_failed || !m_impl->device.recording_active() ||
            m_impl->hud || m_impl->camera_attached || m_impl->invisible ||
            m_impl->world_queue_size != queue_size_before_callback + 1)
        {
            fail_world_collection();
            break;
        }
    }

    if (m_impl->world_collection_failed || !m_impl->device.recording_active())
    {
        const bool aborted = abort_world_queue();
        R_ASSERT2(aborted, "R5 controlled world queue collection abort failed");
        return;
    }
    const bool sealed = seal_world_queue();
    if (!sealed)
    {
        const bool aborted = abort_world_queue();
        R_ASSERT2(aborted, "R5 controlled world queue seal rollback failed");
    }
    R_ASSERT2(sealed, "R5 controlled world queue seal failed");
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
    if (m_impl->world_queue_phase != WorldQueuePhase::Sealed)
        return;

    bool recorded = true;
    for (std::size_t index = 0; index < m_impl->world_queue_size; ++index)
    {
        const WorldSubmission& submission = m_impl->world_queue[index];
        const IndexedDraw draw = { submission.mesh,
            to_vulkan_mvp(submission.model, m_impl->queued_view, m_impl->queued_projection), submission.first_index,
            submission.index_count, submission.vertex_offset, submission.pipeline, submission.draw_kind,
            submission.topology, submission.material };
        if (!m_impl->device.validate_indexed_draw(draw))
        {
            recorded = false;
            break;
        }
    }
    for (std::size_t index = 0; recorded && index < m_impl->world_queue_size; ++index)
    {
        const WorldSubmission& submission = m_impl->world_queue[index];
        const IndexedDraw draw = { submission.mesh,
            to_vulkan_mvp(submission.model, m_impl->queued_view, m_impl->queued_projection), submission.first_index,
            submission.index_count, submission.vertex_offset, submission.pipeline, submission.draw_kind,
            submission.topology, submission.material };
        recorded = m_impl->device.record_indexed_draw(draw);
    }

    if (!recorded)
    {
        const bool discarded = consume_world_queue();
        R_ASSERT2(discarded, "R5 failed world queue discard failed");
        R_ASSERT2(recorded, "R5 world queue recording failed");
        return;
    }
    R_ASSERT2(consume_world_queue(), "R5 world queue consume failed");
}

void R5RenderInterface::Screenshot(ScreenshotMode mode, LPCSTR name) { ScreenshotImpl(mode, name, nullptr); }
void R5RenderInterface::Screenshot(ScreenshotMode mode, CMemoryWriter& writer) { ScreenshotImpl(mode, nullptr, &writer); }
void R5RenderInterface::ScreenshotAsyncBegin() { unsupported("ScreenshotAsyncBegin"); }
void R5RenderInterface::ScreenshotAsyncEnd(CMemoryWriter&) { unsupported("ScreenshotAsyncEnd"); }
void R5RenderInterface::rmNear() { unsupported("rmNear"); }
void R5RenderInterface::rmFar() { unsupported("rmFar"); }
void R5RenderInterface::rmNormal() { unsupported("rmNormal"); }
u32 R5RenderInterface::memory_usage() { return 0; }
u32 R5RenderInterface::active_phase() { return 0; }
void R5RenderInterface::RenderToTarget(RRT) { unsupported("RenderToTarget"); }
void R5RenderInterface::ScreenshotImpl(ScreenshotMode, LPCSTR, CMemoryWriter*) { unsupported("Screenshot"); }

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

bool R5RenderInterface::install_bootstrap_sampled_opaque(const void* dds_bytes,
    std::size_t dds_size) noexcept
{
    if (!m_impl || m_impl->sampled_bootstrap_installed ||
        !m_impl->controlled_renderables[0] || !m_impl->controlled_renderables[0]->valid() ||
        !m_impl->controlled_renderables[0]->visual())
    {
        return false;
    }

    const xray::render::r5::DdsParseResult parsed =
        xray::render::r5::parse_dds(dds_bytes, dds_size, true);
    if (!parsed || parsed.info.array_layers != 1 || parsed.info.cube)
        return false;

    TextureHandle texture = m_impl->device.create_sampled_image(parsed.image_description());
    if (!valid_handle_value(texture))
        return false;

    xray::render::r5::SampledImageInfo uploaded_info;
    if (!m_impl->device.sampled_image_info(texture, uploaded_info) ||
        uploaded_info.format != parsed.info.format || uploaded_info.width != parsed.info.width ||
        uploaded_info.height != parsed.info.height || uploaded_info.mip_levels != parsed.info.mip_levels ||
        uploaded_info.array_layers != parsed.info.array_layers || uploaded_info.cube != parsed.info.cube ||
        uploaded_info.srgb != parsed.info.srgb)
    {
        const bool destroyed = m_impl->device.destroy_sampled_image(texture);
        R_ASSERT2(destroyed, "R5 sampled bootstrap texture rollback failed");
        return false;
    }

    xray::render::r5::SampledOpaqueMaterialHandle backend_material =
        m_impl->device.create_sampled_opaque_material(texture);
    if (!valid_handle_value(backend_material))
    {
        const bool destroyed = m_impl->device.destroy_sampled_image(texture);
        R_ASSERT2(destroyed, "R5 sampled bootstrap texture rollback failed");
        return false;
    }

    const WorldPipelineHandle pipeline = m_impl->device.bootstrap_sampled_opaque_pipeline();
    auto material = publish_sampled_opaque_material(backend_material, texture, pipeline, uploaded_info);
    if (!material)
    {
        const bool material_destroyed = m_impl->device.destroy_sampled_opaque_material(backend_material);
        const bool texture_destroyed = material_destroyed && m_impl->device.destroy_sampled_image(texture);
        R_ASSERT2(material_destroyed && texture_destroyed,
            "R5 sampled bootstrap material publication rollback failed");
        return false;
    }

    const StaticMeshData mesh_data = xray::render::r5::make_static_mesh_data(
        sampled_quad_vertices.data(), sampled_quad_vertices.size(),
        sampled_quad_indices.data(), sampled_quad_indices.size());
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
    geometry = create_sampled_opaque_geometry_record(mesh, material,
        sampled_quad_slice, sampled_quad_bounds);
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

    // Publication is the final fallible operation. All owned resources are complete
    // and privately retained until the existing producer accepts this visual.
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
    if (!m_impl->collect_released_resources())
        return false;
    mesh = {};
    return true;
}

std::shared_ptr<const SampledOpaqueMaterialRecord> R5RenderInterface::publish_sampled_opaque_material(
    SampledOpaqueMaterialHandle handle, TextureHandle texture, WorldPipelineHandle pipeline,
    const SampledImageInfo& image) noexcept
{
    if (!valid_owner_token(m_impl->owner_token) || !valid_handle_value(handle) ||
        !valid_handle_value(texture) || !valid_handle_value(pipeline) ||
        handle.owner != texture.owner || pipeline.owner != texture.owner ||
        image.width == 0 || image.height == 0 || image.mip_levels == 0 ||
        image.array_layers != 1 || image.cube || image.srgb != texture_format_srgb(image.format))
    {
        return {};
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
        return {};
    }

    WorldPipelineCompatibility compatibility;
    const MainPassCompatibility main_pass = m_impl->device.main_pass_compatibility();
    if (!m_impl->device.world_pipeline_compatibility(pipeline, compatibility) ||
        compatibility.handle != pipeline || compatibility.draw_kind != WorldDrawKind::SampledOpaque ||
        compatibility.topology != WorldTopology::TriangleList ||
        !complete_layout_equal(compatibility.vertex_layout, vertex_position_texcoord_layout()) ||
        !valid(validate_main_pass_compatibility(main_pass)) || compatibility.main_pass != main_pass)
    {
        return {};
    }

    for (const auto& entry : m_impl->materials)
    {
        if (entry.record && entry.record->handle() == handle)
            return !entry.release_requested && entry.record->texture() == texture && entry.record->pipeline() == pipeline &&
                    entry.record->image().format == image.format && entry.record->image().width == image.width &&
                    entry.record->image().height == image.height && entry.record->image().mip_levels == image.mip_levels &&
                    entry.record->image().array_layers == image.array_layers && entry.record->image().cube == image.cube &&
                    entry.record->image().srgb == image.srgb ? entry.record : std::shared_ptr<const SampledOpaqueMaterialRecord>{};
    }

    if (!m_impl->device.retain_sampled_opaque_material(handle))
        return {};

    for (auto& entry : m_impl->materials)
    {
        if (entry.record)
            continue;
        try
        {
            entry.record = std::shared_ptr<const SampledOpaqueMaterialRecord>(
                new SampledOpaqueMaterialRecord(m_impl->owner_token, handle, texture, pipeline, image));
            return entry.record;
        }
        catch (...)
        {
            entry = {};
            const bool released = m_impl->device.release_sampled_opaque_material(handle);
            R_ASSERT2(released, "R5 sampled material retain rollback failed");
            return {};
        }
    }
    const bool released = m_impl->device.release_sampled_opaque_material(handle);
    R_ASSERT2(released, "R5 sampled material retain rollback failed");
    return {};
}

bool R5RenderInterface::release_sampled_opaque_material(
    std::shared_ptr<const SampledOpaqueMaterialRecord>& material) noexcept
{
    Impl::MaterialEntry* entry = material ? m_impl->material_entry(material.get()) : nullptr;
    if (!entry || entry->release_requested || material->owner() != m_impl->owner_token)
        return false;
    entry->release_requested = true;
    material.reset();
    return m_impl->collect_released_resources();
}

std::shared_ptr<const GeometryRecord> R5RenderInterface::create_geometry_record(MeshHandle mesh,
    WorldPipelineHandle pipeline, const GeometrySlice& slice,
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
    const IndexedDraw validation = { mesh, {}, slice.first_index, slice.index_count,
        static_cast<std::int32_t>(slice.first_vertex), pipeline };
    if (!m_impl->device.world_pipeline_compatibility(pipeline, compatibility) ||
        compatibility.handle != pipeline || compatibility.draw_kind != WorldDrawKind::PositionColor ||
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
        try
        {
            entry.record = std::shared_ptr<const GeometryRecord>(
                new GeometryRecord(m_impl->owner_token, mesh, pipeline, slice, bounds));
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

std::shared_ptr<const GeometryRecord> R5RenderInterface::create_sampled_opaque_geometry_record(MeshHandle mesh,
    std::shared_ptr<const SampledOpaqueMaterialRecord> material, const GeometrySlice& slice,
    const xray::render::r5::GeometryBounds& bounds) noexcept
{
    const std::size_t mesh_index = m_impl->mesh_entry_index(mesh);
    const std::size_t material_index = material ? m_impl->material_entry_index(material.get()) : m_impl->materials.size();
    if (!valid_owner_token(m_impl->owner_token) || mesh_index >= m_impl->meshes.size() ||
        m_impl->meshes[mesh_index].release_requested || material_index >= m_impl->materials.size() ||
        m_impl->materials[material_index].release_requested ||
        m_impl->materials[material_index].record.get() != material.get() ||
        material->owner() != m_impl->owner_token ||
        material->handle().owner != material->texture().owner ||
        material->pipeline().owner != material->texture().owner ||
        !valid(validate_world_material_contract(WorldDrawKind::SampledOpaque, WorldTopology::TriangleList,
            material->handle())) ||
        !valid(validate_geometry_bounds(bounds)) || !m_impl->device.validate_geometry_slice(mesh, slice))
    {
        return {};
    }

    WorldPipelineCompatibility compatibility;
    const MainPassCompatibility main_pass = m_impl->device.main_pass_compatibility();
    const IndexedDraw validation = { mesh, {}, slice.first_index, slice.index_count,
        static_cast<std::int32_t>(slice.first_vertex), material->pipeline(), WorldDrawKind::SampledOpaque,
        WorldTopology::TriangleList, material->handle() };
    if (!m_impl->device.world_pipeline_compatibility(material->pipeline(), compatibility) ||
        compatibility.handle != material->pipeline() || compatibility.draw_kind != WorldDrawKind::SampledOpaque ||
        compatibility.topology != WorldTopology::TriangleList ||
        !complete_layout_equal(compatibility.vertex_layout, vertex_position_texcoord_layout()) ||
        !valid(validate_main_pass_compatibility(main_pass)) || compatibility.main_pass != main_pass ||
        !m_impl->device.validate_indexed_draw(validation))
    {
        return {};
    }

    for (auto& entry : m_impl->geometries)
    {
        if (entry.record && !entry.pending_release && entry.record->mesh() == mesh &&
            entry.record->pipeline() == material->pipeline() && entry.record->slice() == slice &&
            entry.record->bounds() == bounds && entry.record->draw_kind() == WorldDrawKind::SampledOpaque &&
            entry.record->material().get() == material.get())
        {
            return entry.record;
        }
    }

    for (auto& entry : m_impl->geometries)
    {
        if (entry.record)
            continue;
        try
        {
            entry.record = std::shared_ptr<const GeometryRecord>(
                new GeometryRecord(m_impl->owner_token, mesh, std::move(material), slice, bounds));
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

R5RenderVisual* R5RenderInterface::create_visual(std::shared_ptr<const GeometryRecord> geometry) noexcept
{
    Impl::GeometryEntry* entry = geometry ? m_impl->geometry_entry(geometry.get()) : nullptr;
    if (!entry || entry->pending_release || geometry->owner() != m_impl->owner_token ||
        !valid_owner_token(m_impl->owner_token))
    {
        return nullptr;
    }

    for (auto& slot : m_impl->visuals)
    {
        if (slot)
            continue;
        try
        {
            slot = std::make_unique<R5RenderVisual>(*this, m_impl->owner_token, std::move(geometry));
        }
        catch (...)
        {
            return nullptr;
        }
        if (!slot->belongs_to(*this, m_impl->owner_token))
        {
            slot.reset();
            return nullptr;
        }
        ++entry->visual_count;
        return slot.get();
    }
    return nullptr;
}

R5RenderVisual* R5RenderInterface::duplicate_visual(const R5RenderVisual& visual) noexcept
{
    if (!m_impl->owns_visual_address(&visual) ||
        !visual.belongs_to(*this, m_impl->owner_token))
    {
        return nullptr;
    }
    R5RenderVisual* duplicate = create_visual(visual.geometry());
    if (!duplicate)
        return nullptr;
    duplicate->visibility_ = visual.visibility_;
    duplicate->flags = visual.flags;
    return duplicate;
}

bool R5RenderInterface::destroy_visual(R5RenderVisual*& visual) noexcept
{
    if (!visual || !m_impl->owns_visual_address(visual) || visual->getType() != MT_NORMAL ||
        !visual->belongs_to(*this, m_impl->owner_token))
    {
        return false;
    }

    auto slot = m_impl->visuals.end();
    for (auto candidate = m_impl->visuals.begin(); candidate != m_impl->visuals.end(); ++candidate)
    {
        if (candidate->get() == visual)
        {
            slot = candidate;
            break;
        }
    }
    if (slot == m_impl->visuals.end())
        return false;

    const auto geometry = visual->geometry();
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
    slot->reset();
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
    m_impl->world_collection_failed = false;
    m_impl->world_queue_phase = WorldQueuePhase::Collecting;
    return true;
}

bool R5RenderInterface::collect_world_submission(const R5RenderVisual& visual,
    const Matrix4x4& model) noexcept
{
    if (m_impl->world_queue_phase != WorldQueuePhase::Collecting)
        return false;
    const auto fail_collection = [this]() noexcept {
        m_impl->world_collection_failed = true;
        return false;
    };
    if (m_impl->world_queue_size >= m_impl->world_queue.size() ||
        !m_impl->owns_visual_address(&visual) ||
        !visual.belongs_to(*this, m_impl->owner_token))
    {
        return fail_collection();
    }

    const auto& geometry = visual.geometry();
    Impl::GeometryEntry* entry = geometry ? m_impl->geometry_entry(geometry.get()) : nullptr;
    if (!entry || entry->pending_release || entry->mesh_index >= m_impl->meshes.size() ||
        m_impl->meshes[entry->mesh_index].handle != geometry->mesh() ||
        m_impl->meshes[entry->mesh_index].release_requested)
    {
        return fail_collection();
    }
    if (geometry->draw_kind() == WorldDrawKind::SampledOpaque)
    {
        const auto& material = geometry->material();
        const std::size_t material_index = material ? m_impl->material_entry_index(material.get()) : m_impl->materials.size();
        if (material_index >= m_impl->materials.size() || m_impl->materials[material_index].release_requested ||
            m_impl->materials[material_index].record.get() != material.get() ||
            material->owner() != m_impl->owner_token ||
            material->handle().owner != material->texture().owner ||
            material->pipeline().owner != material->texture().owner ||
            material->handle() != geometry->material_handle() || material->pipeline() != geometry->pipeline() ||
            !valid(validate_world_material_contract(geometry->draw_kind(), geometry->topology(),
                geometry->material_handle())))
        {
            return fail_collection();
        }
    }
    else if (geometry->material())
    {
        return fail_collection();
    }

    const GeometrySlice& slice = geometry->slice();
    const WorldSubmission submission = { geometry->mesh(), geometry->pipeline(), model,
        slice.first_index, slice.index_count, static_cast<std::int32_t>(slice.first_vertex),
        WorldSubmissionFlags::None, geometry->draw_kind(), geometry->topology(), geometry->material_handle() };
    const IndexedDraw validation = { submission.mesh, {}, submission.first_index,
        submission.index_count, submission.vertex_offset, submission.pipeline, submission.draw_kind,
        submission.topology, submission.material };
    if (!valid(validate_world_submission(submission)) ||
        !m_impl->device.validate_geometry_slice(geometry->mesh(), slice) ||
        !valid(xray::render::r5::validate_geometry_bounds(geometry->bounds())) ||
        !m_impl->device.validate_indexed_draw(validation))
    {
        return fail_collection();
    }

    m_impl->world_queue[m_impl->world_queue_size] = submission;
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
        m_impl->world_queue_geometry[index].reset();
        m_impl->world_queue_material[index].reset();
    }
    m_impl->world_queue_size = 0;
    m_impl->world_collection_failed = false;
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
        m_impl->world_queue_geometry[index].reset();
        m_impl->world_queue_material[index].reset();
    }
    m_impl->world_queue_size = 0;
    m_impl->world_collection_failed = false;
    m_impl->world_queue_phase = WorldQueuePhase::Consumed;
    return m_impl->collect_released_resources();
}
