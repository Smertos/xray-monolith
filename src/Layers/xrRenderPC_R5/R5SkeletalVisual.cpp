#ifdef XR_MODULES
#include <ctype.h>
#include <math.h>
#include <string.h>
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.cpu_pipe;
import xr.engine17;
import xr.engine7;
import xr.r54;
import xr.r55;
import xr.r56;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5SkeletalVisual.h"

#include "../../xrCore/xr_ini.h"
#include "../../xrEngine/EnnumerateVertices.h"
#include "../../xrEngine/Fmesh.h"
#include "../../xrEngine/cl_intersect.h"
#endif
#include "../xrRender/Animation.h"
#include "../xrRender/AnimationKeyCalculate.h"
#ifndef XR_MODULES
#include "R5RenderInterface.h"
#include "R5WallmarkProjector.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace
{
bool read_string(IReader& reader, shared_str& destination)
{
    if (reader.elapsed() <= 0)
        return false;
    xr_string value;
    reader.r_stringZ(value);
    destination = value.c_str();
    return true;
}

// CInifile stops the game if it cannot find an included file.
bool includes_exist(IReader& user_data)
{
    const std::string_view text(
        static_cast<const char*>(user_data.pointer()), user_data.elapsed());
    constexpr std::string_view keyword = "#include";
    for (std::size_t at = text.find(keyword); at != text.npos; at = text.find(keyword, at))
    {
        at += keyword.size();
        const std::string_view line = text.substr(at, text.find('\n', at) - at);
        const std::size_t first = line.find('"');
        const std::size_t last = line.rfind('"');
        string_path path;
        if (first != line.npos && last > first &&
            !FS.exist(path, "$game_config$",
                std::string(line.substr(first + 1, last - first - 1)).c_str()))
            return false;
    }
    return true;
}

template <typename Vertex>
bool read_skeletal_vertices(IReader& reader, u32 count, std::vector<Vertex>& vertices)
{
    if (count == 0 || count > static_cast<u32>(reader.elapsed() / sizeof(Vertex)))
        return false;
    vertices.resize(count);
    reader.r(vertices.data(), count * sizeof(Vertex));
    for (Vertex& vertex : vertices)
    {
        if (!std::isfinite(vertex.u))
            vertex.u = 0.f;
        if (!std::isfinite(vertex.v))
            vertex.v = 0.f;
    }
    return true;
}

bool read_indices(IReader& reader, std::vector<u16>& indices)
{
    if (reader.elapsed() < static_cast<int>(sizeof(u32)))
        return false;
    const u32 count = reader.r_u32();
    if (count == 0 || count > static_cast<u32>(reader.elapsed() / sizeof(u16)))
        return false;
    indices.resize(count);
    reader.r(indices.data(), count * sizeof(u16));
    return true;
}

bool geometry_has_bone(const vertBoned1W& vertex, u16 bone_id)
{
    return vertex.matrix == bone_id;
}

bool geometry_has_bone(const vertBoned2W& vertex, u16 bone_id)
{
    return vertex.matrix0 == bone_id || vertex.matrix1 == bone_id;
}

bool geometry_has_bone(const vertBoned3W& vertex, u16 bone_id)
{
    return vertex.m[0] == bone_id || vertex.m[1] == bone_id || vertex.m[2] == bone_id;
}

bool geometry_has_bone(const vertBoned4W& vertex, u16 bone_id)
{
    return vertex.m[0] == bone_id || vertex.m[1] == bone_id || vertex.m[2] == bone_id ||
           vertex.m[3] == bone_id;
}

bool valid_position(const Fvector& position)
{
    return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
}

// R4 stores the weights in 8 bits. The last one is the rest up to 1, which can be
// negative: the weights of many stock characters add up to 1.01.
float r4_weight(float weight)
{
    return std::floor(std::clamp(weight, 0.f, 1.f) * 255.f + .5f) / 255.f;
}

void prepare_weights(vertBoned1W&) {}
void prepare_weights(vertBoned2W& vertex) { vertex.w = r4_weight(vertex.w); }
template <typename Vertex>
void prepare_weights(Vertex& vertex)
{
    for (float& weight : vertex.w)
        weight = r4_weight(weight);
}

bool vertex_valid(const vertBoned1W& vertex, std::size_t bone_count)
{
    return vertex.matrix < bone_count && valid_position(vertex.P);
}
bool vertex_valid(const vertBoned2W& vertex, std::size_t bone_count)
{
    return vertex.matrix0 < bone_count && vertex.matrix1 < bone_count &&
           valid_position(vertex.P) && std::isfinite(vertex.w);
}
template <typename Vertex>
bool vertex_valid(const Vertex& vertex, std::size_t bone_count)
{
    return std::ranges::all_of(vertex.m, [&](u16 bone) { return bone < bone_count; }) &&
           valid_position(vertex.P) &&
           std::ranges::all_of(vertex.w, [](float weight) { return std::isfinite(weight); });
}

// Removes the triangles that cannot be drawn. R4 checks nothing here, so a
// damaged triangle must not cost the whole model.
template <typename Geometry>
std::size_t repair_geometry(Geometry& geometry, std::size_t bone_count)
{
    std::vector<bool> usable(geometry.vertices.size());
    for (std::size_t index = 0; index != usable.size(); ++index)
    {
        usable[index] = vertex_valid(geometry.vertices[index], bone_count);
        if (usable[index])
            prepare_weights(geometry.vertices[index]);
        else
            geometry.vertices[index] = {};
    }
    std::size_t removed = 0;
    for (std::size_t first = 0; first < geometry.indices.size(); first += 3)
    {
        bool keep = first + 3 <= geometry.indices.size();
        for (std::size_t corner = first; keep && corner != first + 3; ++corner)
            keep = geometry.indices[corner] < usable.size() && usable[geometry.indices[corner]];
        if (keep)
            continue;
        // The progressive windows count on the place of the others.
        ++removed;
        for (std::size_t corner = first;
             corner != std::min(first + 3, geometry.indices.size()); ++corner)
            geometry.indices[corner] = 0;
    }
    return removed;
}

bool source_has_bone(const xray::render::r5::SkeletalSourceGeometryRecord& source, u16 bone_id)
{
    return std::visit(
        [bone_id](const auto& geometry)
        {
            return std::any_of(geometry.vertices.begin(), geometry.vertices.end(),
                [bone_id](const auto& vertex)
                { return geometry_has_bone(vertex, bone_id); });
        },
        source.geometry);
}

bool source_has_visible_bone(const xray::render::r5::SkeletalSourceGeometryRecord& source,
    u64 visible_bones)
{
    return std::visit(
        [visible_bones](const auto& geometry)
        {
            return std::any_of(geometry.vertices.begin(), geometry.vertices.end(),
                [visible_bones](const auto& vertex)
                {
                    for (u16 bone_id = 0; bone_id < 64; ++bone_id)
                    {
                        if ((visible_bones & (u64(1) << bone_id)) != 0 &&
                            geometry_has_bone(vertex, bone_id))
                        {
                            return true;
                        }
                    }
                    return false;
                });
        },
        source.geometry);
}

bool skin_vertex(const vertBoned1W& vertex, const std::vector<CBoneInstance>& instances,
    Fvector& position)
{
    if (vertex.matrix >= instances.size())
        return false;
    instances[vertex.matrix].mRenderTransform.transform_tiny(position, vertex.P);
    return true;
}

bool skin_vertex(const vertBoned2W& vertex, const std::vector<CBoneInstance>& instances,
    Fvector& position)
{
    if (vertex.matrix0 >= instances.size() || vertex.matrix1 >= instances.size())
        return false;
    Fvector first;
    Fvector second;
    instances[vertex.matrix0].mRenderTransform.transform_tiny(first, vertex.P);
    instances[vertex.matrix1].mRenderTransform.transform_tiny(second, vertex.P);
    position.lerp(first, second, vertex.w);
    return true;
}

bool skin_vertex(const vertBoned3W& vertex, const std::vector<CBoneInstance>& instances,
    Fvector& position)
{
    if (vertex.m[0] >= instances.size() || vertex.m[1] >= instances.size() ||
        vertex.m[2] >= instances.size())
        return false;
    Fvector first;
    Fvector second;
    Fvector third;
    instances[vertex.m[0]].mRenderTransform.transform_tiny(first, vertex.P);
    instances[vertex.m[1]].mRenderTransform.transform_tiny(second, vertex.P);
    instances[vertex.m[2]].mRenderTransform.transform_tiny(third, vertex.P);
    first.mul(vertex.w[0]);
    second.mul(vertex.w[1]);
    third.mul(1.f - vertex.w[0] - vertex.w[1]);
    position = first;
    position.add(second);
    position.add(third);
    return true;
}

bool skin_vertex(const vertBoned4W& vertex, const std::vector<CBoneInstance>& instances,
    Fvector& position)
{
    if (vertex.m[0] >= instances.size() || vertex.m[1] >= instances.size() ||
        vertex.m[2] >= instances.size() || vertex.m[3] >= instances.size())
        return false;
    Fvector first;
    Fvector second;
    Fvector third;
    Fvector fourth;
    instances[vertex.m[0]].mRenderTransform.transform_tiny(first, vertex.P);
    instances[vertex.m[1]].mRenderTransform.transform_tiny(second, vertex.P);
    instances[vertex.m[2]].mRenderTransform.transform_tiny(third, vertex.P);
    instances[vertex.m[3]].mRenderTransform.transform_tiny(fourth, vertex.P);
    first.mul(vertex.w[0]);
    second.mul(vertex.w[1]);
    third.mul(vertex.w[2]);
    fourth.mul(1.f - vertex.w[0] - vertex.w[1] - vertex.w[2]);
    position = first;
    position.add(second);
    position.add(third);
    position.add(fourth);
    return true;
}

bool skin_surface_vertex(const Fvector& source_position, const Fvector& source_normal,
    const Fvector& source_tangent, const Fvector& source_binormal,
    const std::uint32_t* bone_ids, const float* weights,
    std::size_t influence_count, const std::vector<CBoneInstance>& instances,
    xray::render::r5::VertexDeferredModel& result)
{
    const auto valid_direction = [](const Fvector& direction) noexcept
    {
        return valid_position(direction) && direction.square_magnitude() > EPS_S;
    };
    Fvector source_normal_safe = source_normal;
    Fvector source_tangent_safe = source_tangent;
    Fvector source_binormal_safe = source_binormal;
    if (!valid_direction(source_normal_safe))
        source_normal_safe.set(0.f, 1.f, 0.f);
    if (!valid_direction(source_tangent_safe))
        source_tangent_safe.set(1.f, 0.f, 0.f);
    if (!valid_direction(source_binormal_safe))
        source_binormal_safe.set(0.f, 0.f, 1.f);

    Fvector position;
    Fvector normal;
    Fvector tangent;
    Fvector binormal;
    position.set(0.f, 0.f, 0.f);
    normal.set(0.f, 0.f, 0.f);
    tangent.set(0.f, 0.f, 0.f);
    binormal.set(0.f, 0.f, 0.f);
    for (std::size_t influence = 0; influence < influence_count; ++influence)
    {
        if (bone_ids[influence] >= instances.size() || !std::isfinite(weights[influence]))
        {
            return false;
        }
        const Fmatrix& transform = instances[bone_ids[influence]].mRenderTransform;
        Fvector weighted;
        transform.transform_tiny(weighted, source_position);
        weighted.mul(weights[influence]);
        position.add(weighted);
        transform.transform_dir(weighted, source_normal_safe);
        weighted.mul(weights[influence]);
        normal.add(weighted);
        transform.transform_dir(weighted, source_tangent_safe);
        weighted.mul(weights[influence]);
        tangent.add(weighted);
        transform.transform_dir(weighted, source_binormal_safe);
        weighted.mul(weights[influence]);
        binormal.add(weighted);
    }
    if (!valid_position(position) || !valid_position(normal) || !valid_position(tangent) ||
        !valid_position(binormal))
    {
        return false;
    }
    normal.normalize_safe();
    tangent.normalize_safe();
    binormal.normalize_safe();
    result.position[0] = position.x;
    result.position[1] = position.y;
    result.position[2] = position.z;
    result.position[3] = 1.f;
    result.normal[0] = normal.x;
    result.normal[1] = normal.y;
    result.normal[2] = normal.z;
    result.tangent[0] = tangent.x;
    result.tangent[1] = tangent.y;
    result.tangent[2] = tangent.z;
    result.binormal[0] = binormal.x;
    result.binormal[1] = binormal.y;
    result.binormal[2] = binormal.z;
    return true;
}

bool skin_surface_vertex(const vertBoned1W& vertex, const std::vector<CBoneInstance>& instances,
    xray::render::r5::VertexDeferredModel& result)
{
    const std::uint32_t bones[] = {vertex.matrix};
    const float weights[] = {1.f};
    return skin_surface_vertex(vertex.P, vertex.N, vertex.T, vertex.B, bones, weights, 1, instances,
        result);
}

bool skin_surface_vertex(const vertBoned2W& vertex, const std::vector<CBoneInstance>& instances,
    xray::render::r5::VertexDeferredModel& result)
{
    const std::uint32_t bones[] = {vertex.matrix0, vertex.matrix1};
    const float weights[] = {1.f - vertex.w, vertex.w};
    return skin_surface_vertex(vertex.P, vertex.N, vertex.T, vertex.B, bones, weights, 2, instances,
        result);
}

bool skin_surface_vertex(const vertBoned3W& vertex, const std::vector<CBoneInstance>& instances,
    xray::render::r5::VertexDeferredModel& result)
{
    const std::uint32_t bones[] = {vertex.m[0], vertex.m[1], vertex.m[2]};
    const float weights[] = {vertex.w[0], vertex.w[1], 1.f - vertex.w[0] - vertex.w[1]};
    return skin_surface_vertex(vertex.P, vertex.N, vertex.T, vertex.B, bones, weights, 3, instances,
        result);
}

bool skin_surface_vertex(const vertBoned4W& vertex, const std::vector<CBoneInstance>& instances,
    xray::render::r5::VertexDeferredModel& result)
{
    const std::uint32_t bones[] = {vertex.m[0], vertex.m[1], vertex.m[2], vertex.m[3]};
    const float weights[] = {vertex.w[0], vertex.w[1], vertex.w[2],
        1.f - vertex.w[0] - vertex.w[1] - vertex.w[2]};
    return skin_surface_vertex(vertex.P, vertex.N, vertex.T, vertex.B, bones, weights, 4, instances,
        result);
}

void calculate_bind_m2b(CBoneData& bone, const Fmatrix& parent)
{
    Fmatrix transform;
    transform.mul_43(parent, bone.bind_transform);
    bone.m2b_transform.invert(transform);
    for (CBoneData* child : bone.children)
        calculate_bind_m2b(*child, transform);
}

void collect_bind_transform(const CBoneData& bone, const Fmatrix& parent,
    xr_vector<Fmatrix>& matrices)
{
    Fmatrix& result = matrices[bone.GetSelfID()];
    result.mul_43(parent, bone.bind_transform);
    for (const CBoneData* child : bone.children)
        collect_bind_transform(*child, result, matrices);
}

void collect_group(const CBoneData& bone, xr_vector<u16>& group)
{
    group.push_back(bone.GetSelfID());
    for (const CBoneData* child : bone.children)
    {
        if (!child->IK_data.ik_flags.is(SJointIKData::flBreakable))
            collect_group(*child, group);
    }
}

void attach_group_roots(const CBoneData& bone, xr_vector<xr_vector<u16>>& groups)
{
    if (bone.GetParentID() == BI_NONE || bone.IK_data.ik_flags.is(SJointIKData::flBreakable))
    {
        groups.emplace_back();
        collect_group(bone, groups.back());
    }
    for (const CBoneData* child : bone.children)
        attach_group_roots(*child, groups);
}

} // namespace

R5SkeletalVisual::R5SkeletalVisual(R5RenderInterface& owner,
    xray::render::r5::GeometryOwnerToken owner_token, u32 type,
    const xray::render::r5::GeometryBounds& bounds) noexcept
    : R5RenderVisual(owner, owner_token, type, bounds)
{
    for (CBlend& blend : blend_pool_)
        blend.set_free_state();
}

R5SkeletalVisual::~R5SkeletalVisual() = default;

std::unique_ptr<R5SkeletalVisual> R5SkeletalVisual::Load(
    R5RenderInterface& owner, xray::render::r5::GeometryOwnerToken owner_token, LPCSTR name,
    IReader& reader, u32 type, const xray::render::r5::GeometryBounds& bounds) noexcept
{
    try
    {
        std::unique_ptr<R5SkeletalVisual> visual;
        if (type == MT_SKELETON_ANIM)
        {
            visual = std::unique_ptr<R5SkeletalVisual>(
                new R5AnimatedSkeletalVisual(owner, owner_token, type, bounds));
        }
        else
        {
            visual = std::unique_ptr<R5SkeletalVisual>(
                new R5SkeletalVisual(owner, owner_token, type, bounds));
        }
        if (!visual->belongs_to(owner, owner_token))
            return {};
        reader.rewind();
        if (visual->load(name, reader))
            return visual;
        if (type != MT_SKELETON_ANIM)
            return {};
        // Without its motions, the model can still be drawn. Characters need them.
        if (name && _strnicmp(name, "actors", 6) == 0)
            return {};
        visual = std::unique_ptr<R5SkeletalVisual>(
            new R5SkeletalVisual(owner, owner_token, MT_SKELETON_RIGID, bounds));
        reader.rewind();
        if (!visual->load(name, reader))
            return {};
        Msg("! R5 found no motions for the model '%s', so it does not move", name);
        return visual;
    }
    catch (...)
    {
        return {};
    }
}

std::unique_ptr<R5SkeletalVisual> R5SkeletalVisual::Clone(
    R5RenderInterface& owner, xray::render::r5::GeometryOwnerToken owner_token,
    const R5SkeletalVisual& source) noexcept
{
    try
    {
        const vis_data& visibility = source.visibility_data();
        const xray::render::r5::GeometryBounds bounds = {
            {visibility.sphere.P.x, visibility.sphere.P.y, visibility.sphere.P.z},
            visibility.sphere.R,
            {visibility.box.min.x, visibility.box.min.y, visibility.box.min.z},
            {visibility.box.max.x, visibility.box.max.y, visibility.box.max.z}};
        std::unique_ptr<R5SkeletalVisual> clone;
        if (source.visual_type() == MT_SKELETON_ANIM)
        {
            clone = std::unique_ptr<R5SkeletalVisual>(
                new R5AnimatedSkeletalVisual(owner, owner_token, source.visual_type(), bounds));
        }
        else
        {
            clone = std::unique_ptr<R5SkeletalVisual>(
                new R5SkeletalVisual(owner, owner_token, source.visual_type(), bounds));
        }
        clone->model_name_ = source.model_name_;
        clone->source_geometry_ = source.source_geometry_;
        clone->bone_storage_ = source.bone_storage_;
        clone->bones_ = source.bones_;
        clone->bone_map_ = source.bone_map_;
        clone->motions_ = source.motions_;
        clone->partition_ = source.partition_;
        clone->user_data_ = source.user_data_;
        clone->has_skeleton_ = source.has_skeleton_;
        if (clone->has_skeleton_)
            clone->reset_skeleton();
        return clone;
    }
    catch (...)
    {
        return {};
    }
}

void R5SkeletalVisual::reset_skeleton()
{
    bone_instances_.resize(bones_.size());
    for (CBoneInstance& instance : bone_instances_)
        instance.construct();
    bone_blends_.assign(bones_.size(), {});
    for (CBlend& blend : blend_pool_)
        blend.set_free_state();
    for (BlendSVec& cycles : blend_cycles_)
        cycles.clear();
    blend_fx_.clear();
    wallmarks_.clear();
    channel_factors_.fill(1.f);
    update_callback_ = nullptr;
    update_callback_parameter_ = nullptr;
    blend_destroy_callback_ = nullptr;
    update_tracks_callback_ = nullptr;
#ifdef OPTIMIZE_CALCULATE_BONES
    spatialParent = nullptr;
#endif
    visible_bones_ =
        bones_.size() == 64 ? std::numeric_limits<u64>::max() : ((u64(1) << bones_.size()) - 1);
    const auto root = std::find_if(bones_.begin(), bones_.end(),
        [](const CBoneData* bone) { return bone->GetParentID() == BI_NONE; });
    root_bone_ = static_cast<u16>(root - bones_.begin());
    last_update_time_ = 0;
    bones_valid_ = false;
    calculating_ = false;
    CalculateBones(TRUE);
}

void R5SkeletalVisual::restore_spawn_state()
{
    R5RenderVisual::restore_spawn_state();
    if (has_skeleton_)
        reset_skeleton();
}

bool R5SkeletalVisual::load(LPCSTR name, IReader& reader)
{
    model_name_ = name ? name : "<R5 skeletal visual>";
    has_skeleton_ = reader.find_chunk(OGF_S_BONE_NAMES) != 0;
    reader.rewind();
    if (!has_skeleton_)
    {
        if (getType() == MT_SKELETON_ANIM)
            return false;
        xray::render::r5::SkeletalSourceGeometryRecord record;
        if (!load_geometry_record(reader, record))
            return false;
        source_geometry_->push_back(std::move(record));
        return true;
    }
    if (getType() == MT_SKELETON_GEOMDEF_ST || getType() == MT_SKELETON_GEOMDEF_PM)
        return false;
    if (!load_bones(reader))
        return false;
    if (!load_geometry(reader))
        return false;
    if (getType() == MT_SKELETON_ANIM && !load_motions(name, reader))
        return false;

    reset_skeleton();
    return true;
}

bool R5SkeletalVisual::load_bones(IReader& reader)
{
    IReader* names = reader.open_chunk(OGF_S_BONE_NAMES);
    if (!names || names->elapsed() < static_cast<int>(sizeof(u32)))
    {
        if (names)
            names->close();
        return false;
    }

    std::vector<std::unique_ptr<CBoneData>> storage;
    vecBones bones;
    accel bone_map;
    std::vector<shared_str> parents;
    bool valid = true;
    const u32 count = names->r_u32();
    if (count == 0 || count > 64)
    {
        names->close();
        return false;
    }
    storage.reserve(count);
    bones.reserve(count);
    bone_map.reserve(count);
    parents.reserve(count);
    for (u32 index = 0; valid && index < count; ++index)
    {
        shared_str bone_name;
        shared_str parent_name;
        valid = read_string(*names, bone_name) && read_string(*names, parent_name) &&
                names->elapsed() >= static_cast<int>(sizeof(Fobb));
        if (!valid)
            break;
        xr_string lower_name = bone_name.c_str();
        xr_string lower_parent = parent_name.c_str();
        std::transform(lower_name.begin(), lower_name.end(), lower_name.begin(),
            [](unsigned char value)
            { return static_cast<char>(std::tolower(value)); });
        std::transform(lower_parent.begin(), lower_parent.end(), lower_parent.begin(),
            [](unsigned char value)
            { return static_cast<char>(std::tolower(value)); });
        auto bone = std::make_unique<CBoneData>(static_cast<u16>(index));
        bone->name = lower_name.c_str();
        bone->game_mtl_idx = BI_NONE;
        bone->mass = 0.f;
        bone->center_of_mass.set(0.f, 0.f, 0.f);
        names->r(&bone->obb, sizeof(Fobb));
        parents.emplace_back(lower_parent.c_str());
        bone_map.emplace_back(bone->name, static_cast<u16>(index));
        bones.push_back(bone.get());
        storage.push_back(std::move(bone));
    }
    names->close();
    if (!valid)
        return false;

    std::sort(bone_map.begin(), bone_map.end(), [](const auto& left, const auto& right)
        { return xr_strcmp(left.first, right.first) < 0; });
    for (std::size_t index = 1; index < bone_map.size(); ++index)
    {
        if (xr_strcmp(bone_map[index - 1].first, bone_map[index].first) == 0)
            return false;
    }
    u16 root = BI_NONE;
    for (u16 index = 0; index < bones.size(); ++index)
    {
        if (!parents[index] || !parents[index][0])
        {
            if (root != BI_NONE)
                return false;
            root = index;
            bones[index]->SetParentID(BI_NONE);
            continue;
        }
        const auto found = std::lower_bound(bone_map.begin(), bone_map.end(), parents[index],
            [](const auto& value, const shared_str& key)
            { return xr_strcmp(value.first, key) < 0; });
        if (found == bone_map.end() || xr_strcmp(found->first, parents[index]) != 0 ||
            found->second == index)
            return false;
        bones[index]->SetParentID(found->second);
        bones[found->second]->children.push_back(bones[index]);
    }
    if (root == BI_NONE)
        return false;
    std::vector<const CBoneData*> hierarchy = {bones[root]};
    for (std::size_t index = 0; index < hierarchy.size(); ++index)
        hierarchy.insert(hierarchy.end(), hierarchy[index]->children.begin(),
            hierarchy[index]->children.end());
    if (hierarchy.size() != bones.size())
        return false;

    IReader* ik = reader.open_chunk(OGF_S_IKDATA);
    if (!ik)
        return false;
    for (CBoneData* bone : bones)
    {
        if (ik->elapsed() < static_cast<int>(sizeof(u32)))
        {
            valid = false;
            break;
        }
        const u16 version = static_cast<u16>(ik->r_u32());
        valid = read_string(*ik, bone->game_mtl_name) &&
                ik->elapsed() >= static_cast<int>(sizeof(SBoneShape));
        if (!valid)
            break;
        ik->r(&bone->shape, sizeof(SBoneShape));
        bone->IK_data.Import(*ik, version);
        if (ik->elapsed() < static_cast<int>(2 * sizeof(Fvector) + sizeof(float) + sizeof(Fvector)))
        {
            valid = false;
            break;
        }
        Fvector rotation;
        Fvector translation;
        ik->r_fvector3(rotation);
        ik->r_fvector3(translation);
        bone->bind_transform.setXYZi(rotation);
        bone->bind_transform.translate_over(translation);
        bone->mass = ik->r_float();
        ik->r_fvector3(bone->center_of_mass);
    }
    ik->close();
    if (!valid)
        return false;

    calculate_bind_m2b(*bones[root], Fidentity);
    *bone_storage_ = std::move(storage);
    bones_ = std::move(bones);
    bone_map_ = std::move(bone_map);

    if (IReader* user_data = reader.open_chunk(OGF_S_USERDATA))
    {
        if (includes_exist(*user_data))
        {
            user_data_ =
                std::make_shared<CInifile>(user_data, FS.get_path("$game_config$")->m_Path);
        }
        else
            Msg("! R5 skips the user data of the model '%s', whose include is missing",
                *model_name_);
        user_data->close();
    }
    return true;
}

bool R5SkeletalVisual::load_geometry_record(IReader& reader,
    xray::render::r5::SkeletalSourceGeometryRecord& record)
{
    ogf_header header = {};
    IReader* header_chunk = reader.open_chunk(OGF_HEADER);
    IReader* vertices = reader.open_chunk(OGF_VERTICES);
    IReader* indices = reader.open_chunk(OGF_INDICES);
    bool valid = header_chunk && header_chunk->length() == sizeof(header) && vertices && indices &&
                 vertices->elapsed() >= static_cast<int>(2 * sizeof(u32));
    if (valid)
    {
        header_chunk->r(&header, sizeof(header));
        valid = header.format_version == xrOGF_FormatVersion &&
                (header.type == MT_SKELETON_ANIM || header.type == MT_SKELETON_RIGID ||
                    header.type == MT_SKELETON_GEOMDEF_ST || header.type == MT_SKELETON_GEOMDEF_PM);
        record.visual_type = header.type;
    }
    if (valid)
    {
        if (IReader* texture = reader.open_chunk(OGF_TEXTURE))
        {
            valid = read_string(*texture, record.texture) && read_string(*texture, record.shader);
            texture->close();
        }
    }
    if (valid)
    {
        const u32 format = vertices->r_u32();
        const u32 count = vertices->r_u32();
        switch (format)
        {
        case 1:
        case OGF_VERTEXFORMAT_FVF_1L:
        case OGF_VERTEXFORMAT_FVF_NL:
        {
            xray::render::r5::SkeletalGeometry1W geometry;
            valid = read_skeletal_vertices(*vertices, count, geometry.vertices) &&
                    read_indices(*indices, geometry.indices);
            record.geometry = std::move(geometry);
            break;
        }
        case 2:
        case OGF_VERTEXFORMAT_FVF_2L:
        {
            xray::render::r5::SkeletalGeometry2W geometry;
            valid = read_skeletal_vertices(*vertices, count, geometry.vertices) &&
                    read_indices(*indices, geometry.indices);
            record.geometry = std::move(geometry);
            break;
        }
        case 3:
        case OGF_VERTEXFORMAT_FVF_3L:
        {
            xray::render::r5::SkeletalGeometry3W geometry;
            valid = read_skeletal_vertices(*vertices, count, geometry.vertices) &&
                    read_indices(*indices, geometry.indices);
            record.geometry = std::move(geometry);
            break;
        }
        case 4:
        case OGF_VERTEXFORMAT_FVF_4L:
        {
            xray::render::r5::SkeletalGeometry4W geometry;
            valid = read_skeletal_vertices(*vertices, count, geometry.vertices) &&
                    read_indices(*indices, geometry.indices);
            record.geometry = std::move(geometry);
            break;
        }
        default:
            valid = false;
            break;
        }
        if (valid)
        {
            const std::size_t bone_count = bones_.empty() ? 64 : bones_.size();
            const std::size_t removed = std::visit([bone_count](auto& geometry)
                { return repair_geometry(geometry, bone_count); }, record.geometry);
            if (removed != 0)
            {
                Msg("! R5 skips %zu damaged triangles of the model '%s'", removed,
                    *model_name_);
            }
            try
            {
                std::visit(
                    [&record](const auto& geometry)
                    {
                        record.indices32.assign(geometry.indices.begin(),
                            geometry.indices.end());
                    },
                    record.geometry);
                if (header.type == MT_SKELETON_GEOMDEF_PM)
                {
                    IReader* slide_windows = reader.open_chunk(OGF_SWIDATA);
                    valid = slide_windows &&
                            slide_windows->elapsed() >=
                                static_cast<int>(5 * sizeof(u32) + sizeof(FSlideWindow));
                    if (valid)
                    {
                        slide_windows->advance(4 * sizeof(u32));
                        const u32 window_count = slide_windows->r_u32();
                        valid = window_count != 0 &&
                                window_count <= static_cast<u32>(slide_windows->elapsed() /
                                                                 sizeof(FSlideWindow));
                        if (valid)
                        {
                            FSlideWindow full_lod = {};
                            slide_windows->r(&full_lod, sizeof(full_lod));
                            const std::size_t first_index = full_lod.offset;
                            const std::size_t index_count =
                                static_cast<std::size_t>(full_lod.num_tris) * 3U;
                            valid = full_lod.num_verts != 0 && index_count != 0 &&
                                    first_index <= record.indices32.size() &&
                                    index_count <= record.indices32.size() - first_index;
                            if (valid)
                            {
                                record.indices32 = std::vector<std::uint32_t>(
                                    record.indices32.begin() + first_index,
                                    record.indices32.begin() + first_index + index_count);
                            }
                        }
                    }
                    if (slide_windows)
                        slide_windows->close();
                }
            }
            catch (...)
            {
                valid = false;
            }
        }
    }
    if (header_chunk)
        header_chunk->close();
    if (vertices)
        vertices->close();
    if (indices)
        indices->close();
    return valid;
}

bool R5SkeletalVisual::load_geometry(IReader& reader)
{
    IReader* children = reader.open_chunk(OGF_CHILDREN);
    if (!children)
        return true;

    std::vector<xray::render::r5::SkeletalSourceGeometryRecord> records;
    for (u32 child_index = 0;; ++child_index)
    {
        IReader* child = children->open_chunk(child_index);
        if (!child)
            break;
        xray::render::r5::SkeletalSourceGeometryRecord record;
        const bool usable =
            load_geometry_record(*child, record) && record.visual_type != MT_SKELETON_ANIM;
        child->close();
        if (usable)
            records.push_back(std::move(record));
        else
            Msg("! R5 skips the damaged surface %u of the model '%s'", child_index, *model_name_);
    }
    children->close();
    *source_geometry_ = std::move(records);
    return true;
}

bool R5SkeletalVisual::load_motions(LPCSTR name, IReader& reader)
{
    std::vector<MotionsSlot> slots;
    // Another model may have loaded the file with other bones. A bone without
    // motions keeps its bind pose.
    const auto add_slot = [&](MotionsSlot&& slot)
    {
        slot.bone_motions.resize(bones_.size());
        for (u16 bone = 0; bone < bones_.size(); ++bone)
            slot.bone_motions[bone] = slot.motions.bone_motions(bones_[bone]->name);
        slots.push_back(std::move(slot));
    };
    // As in R4, the model does without a motion file that cannot be used.
    const auto load_motion_file = [&](LPCSTR reference)
    {
        string_path path;
        MotionsSlot slot;
        IReader* motion_reader = nullptr;
        if (FS.exist(path, "$level$", reference) || FS.exist(path, "$game_meshes$", reference))
            motion_reader = FS.r_open(path);
        const bool created =
            motion_reader && slot.motions.create(reference, motion_reader, &bones_);
        if (motion_reader)
            FS.r_close(motion_reader);
        if (created)
            add_slot(std::move(slot));
        else
            Msg("! R5 cannot use the motions '%s' of the model '%s'", reference, *model_name_);
    };
    const auto load_motion_reference = [&](LPCSTR reference)
    {
        if (strstr(reference, "\\*.omf"))
        {
            FS_FileSet files;
            FS.file_list(files, "$game_meshes$", FS_ListFiles, reference);
            FS.file_list(files, "$level$", FS_ListFiles, reference);
            for (const auto& file : files)
                load_motion_file(file.name.c_str());
            return;
        }
        string_path motion_name;
        xr_strcpy(motion_name, reference);
        if (!strext(motion_name))
            xr_strcat(motion_name, ".omf");
        load_motion_file(motion_name);
    };

    if (IReader* references = reader.open_chunk(OGF_S_MOTION_REFS2))
    {
        const u32 count = references->elapsed() >= static_cast<int>(sizeof(u32)) ?
            references->r_u32() : 0;
        shared_str reference;
        for (u32 index = 0; index < count && read_string(*references, reference); ++index)
            load_motion_reference(reference.c_str());
        references->close();
    }
    else if (IReader* references = reader.open_chunk(OGF_S_MOTION_REFS))
    {
        shared_str list;
        const u32 count = read_string(*references, list) ? _GetItemCount(list.c_str()) : 0;
        references->close();
        for (u32 index = 0; index < count; ++index)
        {
            string_path reference;
            _GetItem(list.c_str(), index, reference);
            load_motion_reference(reference);
        }
    }
    else
    {
        MotionsSlot slot;
        string_path identity;
        strconcat(sizeof(identity), identity, name ? name : model_name_.c_str(), ".ogf");
        if (slot.motions.create(identity, &reader, &bones_))
            add_slot(std::move(slot));
    }
    if (slots.empty())
        return false;
    partition_ = slots.front().motions.partition();
    if (!partition_)
        return false;
    partition_->load(this, name ? name : model_name_.c_str());
    motions_ = std::move(slots);
    return true;
}

void R5SkeletalVisual::build_bone_matrix(const CBoneData& bone, CBoneInstance& instance,
    const Fmatrix& parent, u8 channel_mask)
{
    const bool moves = std::ranges::any_of(bone_blends_[bone.GetSelfID()],
        [&](const CBlend* blend)
        { return LL_GetMotion(blend->motionID, bone.GetSelfID()) != nullptr; });
    if (!moves)
    {
        if (LL_GetBoneVisible(bone.GetSelfID()))
        {
            instance.mTransform.mul_43(parent, bone.bind_transform);
            instance.mTransformHidden = instance.mTransform;
        }
        else
        {
            instance.mTransform.c = parent.c;
            instance.mTransformHidden.mul_43(parent, bone.bind_transform);
        }
        return;
    }
    SKeyTable keys;
    LL_BuldBoneMatrixDequatize(&bone, channel_mask, keys);
    LL_BoneMatrixBuild(bone.GetSelfID(), instance, &parent, keys);
}

void R5SkeletalVisual::Bone_Calculate(CBoneData* bone, Fmatrix* parent)
{
    CBoneInstance& instance = LL_GetBoneInstance(bone->GetSelfID());
    if (!instance.callback_overwrite())
        build_bone_matrix(*bone, instance, *parent, u8(-1));
    if (instance.callback())
        instance.callback()(&instance);
    instance.mRenderTransform.mul_43(instance.mTransform, bone->m2b_transform);
    for (CBoneData* child : bone->children)
        Bone_Calculate(child, &instance.mTransform);
}

void R5SkeletalVisual::calculate_bone_chain(const CBoneData& bone, CBoneInstance& instance,
    u8 channel_mask, bool ignore_callbacks)
{
    Fmatrix parent = Fidentity;
    if (bone.GetParentID() != BI_NONE)
    {
        CBoneInstance parent_instance = LL_GetBoneInstance(bone.GetParentID());
        calculate_bone_chain(LL_GetData(bone.GetParentID()), parent_instance, channel_mask,
            ignore_callbacks);
        parent = parent_instance.mTransform;
    }
    const BoneCallback callback = instance.callback();
    const BOOL overwrite = instance.callback_overwrite();
    if (ignore_callbacks)
        instance.set_callback(instance.callback_type(), nullptr, instance.callback_param(), FALSE);
    if (!instance.callback_overwrite())
        build_bone_matrix(bone, instance, parent, channel_mask);
    if (instance.callback())
        instance.callback()(&instance);
    instance.mRenderTransform.mul_43(instance.mTransform, bone.m2b_transform);
    if (ignore_callbacks)
        instance.set_callback(instance.callback_type(), callback, instance.callback_param(),
            overwrite);
}

void R5SkeletalVisual::Bone_GetAnimPos(Fmatrix& position, u16 id, u8 channel_mask,
    bool ignore_callbacks)
{
    R_ASSERT(id < LL_BoneCount());
    CBoneInstance instance = LL_GetBoneInstance(id);
    calculate_bone_chain(LL_GetData(id), instance, channel_mask, ignore_callbacks);
    position = instance.mTransform;
}

bool R5SkeletalVisual::PickBone(const Fmatrix& parent_xform, pick_result& result, float distance,
    const Fvector& start, const Fvector& direction, u16 bone_id)
{
    if (bone_id >= bones_.size())
        return false;

    CalculateBones(TRUE);
    Fmatrix inverse;
    inverse.invert(parent_xform);
    Fvector model_start;
    Fvector model_direction;
    inverse.transform_tiny(model_start, start);
    inverse.transform_dir(model_direction, direction);

    bool intersected = false;
    float closest = distance;
    Fvector closest_triangle[3];
    for (const auto& record : *source_geometry_)
    {
        std::visit(
            [&](const auto& geometry)
            {
                const auto& vertices = geometry.vertices;
                const auto& indices = geometry.indices;
                for (std::size_t index = 0; index + 2 < indices.size(); index += 3)
                {
                    const u16 first_index = indices[index];
                    const u16 second_index = indices[index + 1];
                    const u16 third_index = indices[index + 2];
                    if (first_index >= vertices.size() || second_index >= vertices.size() ||
                        third_index >= vertices.size())
                        continue;
                    if (!geometry_has_bone(vertices[first_index], bone_id) &&
                        !geometry_has_bone(vertices[second_index], bone_id) &&
                        !geometry_has_bone(vertices[third_index], bone_id))
                        continue;

                    Fvector triangle[3];
                    if (!skin_vertex(vertices[first_index], bone_instances_, triangle[0]) ||
                        !skin_vertex(vertices[second_index], bone_instances_, triangle[1]) ||
                        !skin_vertex(vertices[third_index], bone_instances_, triangle[2]))
                        continue;
                    float u = 0.f;
                    float v = 0.f;
                    float range = closest;
                    if (!CDB::TestRayTri(model_start, model_direction, triangle, u, v, range,
                            true) ||
                        range < 0.f || range >= closest)
                        continue;

                    closest = range;
                    closest_triangle[0] = triangle[0];
                    closest_triangle[1] = triangle[1];
                    closest_triangle[2] = triangle[2];
                    intersected = true;
                }
            },
            record.geometry);
    }
    if (!intersected)
        return false;

    result.dist = closest;
    result.normal.mknormal(closest_triangle[0], closest_triangle[1], closest_triangle[2]);
    parent_xform.transform_dir(result.normal);
    for (u32 vertex = 0; vertex < 3; ++vertex)
        parent_xform.transform_tiny(result.tri[vertex], closest_triangle[vertex]);
    return true;
}

void R5SkeletalVisual::EnumBoneVertices(SEnumVerticesCallback& callback, u16 bone_id)
{
    const auto enumerate = [&](const R5SkeletalVisual& visual)
    {
        for (const auto& record : *visual.source_geometry_)
        {
            std::visit(
                [&](const auto& geometry)
                {
                    for (const auto& vertex : geometry.vertices)
                    {
                        if (geometry_has_bone(vertex, bone_id))
                            callback(vertex.P);
                    }
                },
                record.geometry);
        }
    };
    if (!source_geometry_->empty())
    {
        enumerate(*this);
        return;
    }
    for (R5RenderVisual* child : child_visuals())
    {
        const R5SkeletalVisual* skeletal = dynamic_cast<const R5SkeletalVisual*>(child);
        if (skeletal && !skeletal->has_skeleton_)
            enumerate(*skeletal);
    }
}

u16 R5SkeletalVisual::LL_BoneID(LPCSTR name)
{
    if (!name)
        return BI_NONE;
    const auto found =
        std::lower_bound(bone_map_.begin(), bone_map_.end(), name, [](const auto& value, LPCSTR key)
            { return xr_strcmp(value.first, key) < 0; });
    return found != bone_map_.end() && xr_strcmp(found->first, name) == 0 ? found->second : BI_NONE;
}

u16 R5SkeletalVisual::LL_BoneID(const shared_str& name)
{
    return LL_BoneID(name.c_str());
}
LPCSTR R5SkeletalVisual::LL_BoneName_dbg(u16 id)
{
    return id < bones_.size() ? bones_[id]->name.c_str() : nullptr;
}
CInifile* R5SkeletalVisual::LL_UserData()
{
    return user_data_.get();
}
IKinematics::accel* R5SkeletalVisual::LL_Bones()
{
    return &bone_map_;
}
CBoneInstance& R5SkeletalVisual::LL_GetBoneInstance(u16 id)
{
    R_ASSERT(id < bone_instances_.size());
    return bone_instances_[id];
}
CBoneData& R5SkeletalVisual::LL_GetData(u16 id)
{
    R_ASSERT(id < bones_.size());
    return *bones_[id];
}
const IBoneData& R5SkeletalVisual::GetBoneData(u16 id) const
{
    R_ASSERT(id < bones_.size());
    return *bones_[id];
}
u16 R5SkeletalVisual::LL_BoneCount() const
{
    return static_cast<u16>(bones_.size());
}
u16 R5SkeletalVisual::LL_VisibleBoneCount()
{
    return static_cast<u16>(btwCount1(visible_bones_));
}
Fmatrix& R5SkeletalVisual::LL_GetTransform(u16 id)
{
    return LL_GetBoneVisible(id) ? bone_instances_[id].mTransform
                                 : bone_instances_[id].mTransformHidden;
}
const Fmatrix& R5SkeletalVisual::LL_GetTransform(u16 id) const
{
    return (visible_bones_ & (u64(1) << id)) ? bone_instances_[id].mTransform
                                             : bone_instances_[id].mTransformHidden;
}
Fmatrix& R5SkeletalVisual::LL_GetTransform_R(u16 id)
{
    return bone_instances_[id].mRenderTransform;
}
Fobb& R5SkeletalVisual::LL_GetBox(u16 id)
{
    return bones_[id]->obb;
}
const Fbox& R5SkeletalVisual::GetBox() const
{
    return const_cast<R5SkeletalVisual*>(this)->getVisData().box;
}

void R5SkeletalVisual::LL_GetBindTransform(xr_vector<Fmatrix>& matrices)
{
    matrices.resize(bones_.size());
    collect_bind_transform(*bones_[root_bone_], Fidentity, matrices);
}

int R5SkeletalVisual::LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups)
{
    groups.clear();
    attach_group_roots(*bones_[root_bone_], groups);
    return static_cast<int>(groups.size());
}

u16 R5SkeletalVisual::LL_GetBoneRoot()
{
    return root_bone_;
}
void R5SkeletalVisual::LL_SetBoneRoot(u16 id)
{
    R_ASSERT(id < bones_.size());
    root_bone_ = id;
    CalculateBones_Invalidate();
}
BOOL R5SkeletalVisual::LL_GetBoneVisible(u16 id)
{
    return !!(visible_bones_ & (u64(1) << id));
}

void R5SkeletalVisual::LL_SetBoneVisible(u16 id, BOOL visible, BOOL recursive)
{
    R_ASSERT(id < bones_.size());
    if (id >= bones_.size())
        return;
    const u64 bit = u64(1) << id;
    if (visible)
    {
        visible_bones_ |= bit;
        bone_instances_[id].mTransform = bone_instances_[id].mTransformHidden;
        CalculateBones_Invalidate();
    }
    else
    {
        visible_bones_ &= ~bit;
        CBoneInstance& instance = bone_instances_[id];
        instance.mTransformHidden = instance.mTransform;
        instance.mTransform.scale(0.f, 0.f, 0.f);
        const u16 parent_id = bones_[id]->GetParentID();
        if (parent_id < bones_.size() && parent_id != BI_NONE)
            instance.mTransform.c = bone_instances_[parent_id].mTransform.c;
        instance.mRenderTransform.mul_43(instance.mTransform, bones_[id]->m2b_transform);
    }
    if (recursive)
    {
        for (CBoneData* child : bones_[id]->children)
            LL_SetBoneVisible(child->GetSelfID(), visible, TRUE);
    }
}

u64 R5SkeletalVisual::LL_GetBonesVisible()
{
    return visible_bones_;
}
void R5SkeletalVisual::LL_SetBonesVisible(u64 mask)
{
    visible_bones_ = 0;
    for (u16 id = 0; id < bones_.size(); ++id)
    {
        const u64 bit = u64(1) << id;
        if ((mask & bit) != 0)
        {
            visible_bones_ |= bit;
            continue;
        }
        CBoneInstance& instance = bone_instances_[id];
        instance.mTransformHidden = instance.mTransform;
        instance.mTransform.scale(0.f, 0.f, 0.f);
        const u16 parent_id = bones_[id]->GetParentID();
        if (parent_id < bones_.size() && parent_id != BI_NONE)
            instance.mTransform.c = bone_instances_[parent_id].mTransform.c;
        instance.mRenderTransform.mul_43(instance.mTransform, bones_[id]->m2b_transform);
    }
    CalculateBones_Invalidate();
}
IRenderVisual* R5SkeletalVisual::GetVisualByBone(u16 bone_id)
{
    if (bone_id >= bones_.size())
        return nullptr;
    for (R5RenderVisual* child : child_visuals())
    {
        R5SkeletalVisual* skeletal = dynamic_cast<R5SkeletalVisual*>(child);
        if (!skeletal || skeletal->has_skeleton_)
            continue;
        if (std::any_of(skeletal->source_geometry_->begin(), skeletal->source_geometry_->end(),
                [bone_id](const auto& source)
                { return source_has_bone(source, bone_id); }))
        {
            return skeletal;
        }
    }
    return std::any_of(source_geometry_->begin(), source_geometry_->end(),
               [bone_id](const auto& source)
               { return source_has_bone(source, bone_id); })
               ? this
               : nullptr;
}
IRenderVisual* R5SkeletalVisual::GetVisualByBone(LPCSTR bone_name)
{
    const u16 bone_id = LL_BoneID(bone_name);
    return bone_id == BI_NONE ? nullptr : GetVisualByBone(bone_id);
}

void R5SkeletalVisual::CalculateBones(BOOL force_exact)
{
    if (calculating_ ||
        (bones_valid_ && !bones_dirty_ && last_bone_calculation_time_ == Device.dwTimeGlobal))
        return;
    calculating_ = true;
    OnCalculateBones();
    if (!force_exact && bones_valid_ && !bones_dirty_ &&
        Device.dwTimeGlobal < last_bone_calculation_time_ + UCalc_Interval)
    {
        calculating_ = false;
        return;
    }
    Fmatrix identity = Fidentity;
    Bone_Calculate(bones_[root_bone_], &identity);
    bones_valid_ = true;
    bones_dirty_ = false;
    last_bone_calculation_time_ = Device.dwTimeGlobal;
    calculating_ = false;
    if (update_callback_)
        update_callback_(this);
}

void R5SkeletalVisual::CalculateBones_Invalidate()
{
    bones_dirty_ = true;
}
void R5SkeletalVisual::Callback(UpdateCallback callback, void* parameter)
{
    update_callback_ = callback;
    update_callback_parameter_ = parameter;
}
void R5SkeletalVisual::SetUpdateCallback(UpdateCallback callback)
{
    update_callback_ = callback;
}
void R5SkeletalVisual::SetUpdateCallbackParam(void* parameter)
{
    update_callback_parameter_ = parameter;
}
bool R5SkeletalVisual::NeedUCalc()
{
    return !bones_valid_ || bones_dirty_;
}
UpdateCallback R5SkeletalVisual::GetUpdateCallback()
{
    return update_callback_;
}
void* R5SkeletalVisual::GetUpdateCallbackParam()
{
    return update_callback_parameter_;
}
IRenderVisual* R5SkeletalVisual::dcast_RenderVisual()
{
    return this;
}
IKinematics* R5SkeletalVisual::dcast_PKinematics()
{
    return has_skeleton_ ? this : nullptr;
}
IKinematicsAnimated* R5SkeletalVisual::dcast_PKinematicsAnimated()
{
    return nullptr;
}
#ifdef DEBUG
void R5SkeletalVisual::DebugRender(Fmatrix&)
{
    CalculateBones(TRUE);
}
shared_str R5SkeletalVisual::getDebugName()
{
    return model_name_;
}
#endif

void R5SkeletalVisual::OnCalculateBones()
{
    UpdateTracks();
}
#ifdef DEBUG
std::pair<LPCSTR, LPCSTR> R5SkeletalVisual::LL_MotionDefName_dbg(MotionID id)
{
    if (!valid_motion(id))
        return {nullptr, nullptr};
    for (const auto& entry : *motions_[id.slot].motions.motion_map())
    {
        if (entry.second == id.idx)
            return {entry.first.c_str(), motions_[id.slot].motions.id().c_str()};
    }
    return {nullptr, nullptr};
}
void R5SkeletalVisual::LL_DumpBlends_dbg()
{
    for (const CBlend& blend : blend_pool_)
    {
        if (blend.blend_state() != CBlend::eFREE_SLOT)
            Msg("R5 blend motion=%u:%u amount=%f time=%f/%f", blend.motionID.slot,
                blend.motionID.idx, blend.blendAmount, blend.timeCurrent, blend.timeTotal);
    }
}
#endif

u32 R5SkeletalVisual::LL_PartBlendsCount(u32 part)
{
    return part < MAX_PARTS ? blend_cycles_[part].size() : 0;
}
CBlend* R5SkeletalVisual::LL_PartBlend(u32 part, u32 index)
{
    return part < MAX_PARTS && index < blend_cycles_[part].size() ? blend_cycles_[part][index]
                                                                  : nullptr;
}
void R5SkeletalVisual::LL_IterateBlends(IterateBlendsCallback& callback)
{
    for (CBlend& blend : blend_pool_)
        if (blend.blend_state() != CBlend::eFREE_SLOT)
            callback(blend);
}
u16 R5SkeletalVisual::LL_MotionsSlotCount()
{
    return static_cast<u16>(motions_.size());
}
const shared_motions& R5SkeletalVisual::LL_MotionsSlot(u16 index)
{
    R_ASSERT(index < motions_.size());
    return motions_[index].motions;
}
CMotionDef* R5SkeletalVisual::LL_GetMotionDef(MotionID id)
{
    return valid_motion(id) ? motions_[id.slot].motions.motion_def(id.idx) : nullptr;
}
CMotion* R5SkeletalVisual::LL_GetRootMotion(MotionID id)
{
    return LL_GetMotion(id, root_bone_);
}
CMotion* R5SkeletalVisual::LL_GetMotion(MotionID id, u16 bone_id)
{
    if (!valid_motion(id) || bone_id >= bones_.size())
        return nullptr;
    MotionVec* motions = motions_[id.slot].bone_motions[bone_id];
    return motions && id.idx < motions->size() ? &motions->at(id.idx) : nullptr;
}

void R5SkeletalVisual::LL_BuldBoneMatrixDequatize(const CBoneData* bone, u8 channel_mask,
    SKeyTable& keys)
{
    CKey base_keys[MAX_CHANNELS][MAX_BLENDED];
    for (CBlend* blend : bone_blends_[bone->GetSelfID()])
    {
        if (blend->channel >= MAX_CHANNELS || !(channel_mask & (1 << blend->channel)))
            continue;
        int& count = keys.chanel_blend_conts[blend->channel];
        if (count >= MAX_BLENDED)
            continue;
        CMotion* motion = LL_GetMotion(blend->motionID, bone->GetSelfID());
        if (!motion)
            continue;
        keys.blends[blend->channel][count] = blend;
        Dequantize(keys.keys[blend->channel][count], *blend, *motion);
        QR2Quat(motion->_keysR[0], base_keys[blend->channel][count].Q);
        if (motion->test_flag(flTKeyPresent))
        {
            if (motion->test_flag(flTKey16IsBit))
                QT16_2T(motion->_keysT16[0], *motion, base_keys[blend->channel][count].T);
            else
                QT8_2T(motion->_keysT8[0], *motion, base_keys[blend->channel][count].T);
        }
        else
            base_keys[blend->channel][count].T = motion->_initT;
        ++count;
    }
    // R4 channels 0 and 1 are interpolated against the current pose. Only
    // channels 2 and 3 are additive and therefore subtract their bind key.
    for (u16 channel = 2; channel < MAX_CHANNELS; ++channel)
        keys_substruct(keys.keys[channel], base_keys[channel], keys.chanel_blend_conts[channel]);
}

void R5SkeletalVisual::LL_BoneMatrixBuild(u16 bone_id, CBoneInstance& instance,
    const Fmatrix* parent, const SKeyTable& keys)
{
    CKey channel_keys[MAX_CHANNELS];
    animation::channel_def definitions[MAX_CHANNELS];
    u16 channel_count = 0;
    for (u16 channel = 0; channel < MAX_CHANNELS; ++channel)
    {
        if (channel != 0 && keys.chanel_blend_conts[channel] == 0)
            continue;
        definitions[channel_count].factor = channel_factors_[channel];
        definitions[channel_count].rule.intern_ = animation::lerp;
        definitions[channel_count].rule.extern_ = channel < 2 ? animation::lerp : animation::add;
        process_single_channel(channel_keys[channel_count], definitions[channel_count],
            keys.keys[channel], keys.blends[channel],
            keys.chanel_blend_conts[channel]);
        ++channel_count;
    }
    CKey result;
    MixChannels(result, channel_keys, definitions, channel_count);
    Fmatrix local;
    local.mk_xform(result.Q, result.T);
    if (LL_GetBoneVisible(bone_id))
    {
        instance.mTransform.mul_43(*parent, local);
        instance.mTransformHidden = instance.mTransform;
    }
    else
    {
        instance.mTransform.c = parent->c;
        instance.mTransformHidden.mul_43(*parent, local);
    }
}

IBlendDestroyCallback* R5SkeletalVisual::GetBlendDestroyCallback()
{
    return blend_destroy_callback_;
}
void R5SkeletalVisual::SetBlendDestroyCallback(IBlendDestroyCallback* callback)
{
    blend_destroy_callback_ = callback;
}
void R5SkeletalVisual::SetUpdateTracksCalback(IUpdateTracksCallback* callback)
{
    update_tracks_callback_ = callback;
}
IUpdateTracksCallback* R5SkeletalVisual::GetUpdateTracksCalback()
{
    return update_tracks_callback_;
}
MotionID R5SkeletalVisual::LL_MotionID(LPCSTR name)
{
    return find_motion(name, true).valid() ? find_motion(name, true) : find_motion(name, false);
}
u16 R5SkeletalVisual::LL_PartID(LPCSTR name)
{
    return partition_ ? partition_->part_id(name) : BI_NONE;
}

bool R5SkeletalVisual::valid_motion(MotionID id) const noexcept
{
    if (!id.valid() || id.slot >= motions_.size() ||
        root_bone_ >= motions_[id.slot].bone_motions.size())
        return false;
    const MotionsSlot& slot = motions_[id.slot];
    MotionVec* root_motions = slot.bone_motions[root_bone_];
    MotionDefVec* definitions = const_cast<shared_motions&>(slot.motions).motion_defs();
    return root_motions && definitions && id.idx < root_motions->size() &&
           id.idx < definitions->size();
}

MotionID R5SkeletalVisual::find_motion(LPCSTR name, bool cycle) const
{
    MotionID result;
    if (!name)
        return result;
    for (int slot = static_cast<int>(motions_.size()) - 1; slot >= 0; --slot)
    {
        accel_map* map = cycle ? const_cast<shared_motions&>(motions_[slot].motions).cycle()
                               : const_cast<shared_motions&>(motions_[slot].motions).fx();
        const auto found = map->find(name);
        if (found != map->end())
        {
            result.set(static_cast<u16>(slot), found->second);
            break;
        }
    }
    return result;
}

CBlend* R5SkeletalVisual::create_blend()
{
    UpdateTracks();
    for (CBlend& blend : blend_pool_)
    {
        if (blend.blend_state() == CBlend::eFREE_SLOT)
            return &blend;
    }
    return nullptr;
}

void R5SkeletalVisual::attach_blend(CBoneData& bone, CBlend* blend)
{
    auto& blends = bone_blends_[bone.GetSelfID()];
    if (blends.size() == MAX_BLENDED)
    {
        const auto weakest = std::min_element(blends.begin(), blends.end(),
            [](const CBlend* left, const CBlend* right)
            { return left->blendAmount < right->blendAmount; });
        blends.erase(weakest);
    }
    blends.push_back(blend);
}

void R5SkeletalVisual::detach_blend(CBoneData& bone, CBlend* blend)
{
    auto& blends = bone_blends_[bone.GetSelfID()];
    blends.erase(std::remove(blends.begin(), blends.end(), blend), blends.end());
}

void R5SkeletalVisual::destroy_blend(CBlend& blend)
{
    if (blend_destroy_callback_)
        blend_destroy_callback_->BlendDestroy(blend);
    if (partition_ && blend.bone_or_part < MAX_PARTS)
    {
        if (const CPartDef* part = partition_->part(blend.bone_or_part))
        {
            for (u32 bone : part->bones)
            {
                if (bone < bones_.size())
                    detach_blend(*bones_[bone], &blend);
            }
        }
    }
    blend.set_free_state();
}

CBlend* R5SkeletalVisual::LL_PlayCycle(u16 part, MotionID motion, BOOL mixing, float accrue,
    float falloff, float speed, BOOL no_loop,
    PlayCallback callback, LPVOID callback_parameter, u8 channel)
{
    if (!valid_motion(motion) || !partition_ || channel >= MAX_CHANNELS)
        return nullptr;
    if (part == BI_NONE)
    {
        for (u16 index = 0; index < MAX_PARTS; ++index)
            LL_PlayCycle(index, motion, mixing, accrue, falloff, speed, no_loop, callback,
                callback_parameter, channel);
        return nullptr;
    }
    if (part >= MAX_PARTS)
        return nullptr;
    CPartDef* definition = (*partition_)[part];
    if (!definition)
        return nullptr;
    if (channel == 0)
    {
        if (mixing)
        {
            for (CBlend* old : blend_cycles_[part])
            {
                if (old->channel == channel)
                {
                    old->set_falloff_state();
                    old->blendFalloff = falloff;
                    old->stop_at_end_callback = FALSE;
                }
            }
        }
        else
            LL_CloseCycle(part, 1 << channel);
    }
    CBlend* blend = create_blend();
    // Callers rely on the new animation and wait for its end, so an old one goes.
    BlendSVec& cycles = blend_cycles_[part];
    if (!cycles.empty() && (!blend || !cycles.has_room()))
    {
        const u32 weakest = weakest_blend(cycles);
        destroy_blend(*cycles[weakest]);
        cycles.erase(weakest);
        if (!blend)
            blend = create_blend();
    }
    if (!blend)
        return nullptr;
    blend->set_accrue_state();
    blend->blendAmount = mixing ? EPS_S : 1.f;
    blend->blendAccrue = accrue;
    blend->blendFalloff = 0.f;
    blend->blendPower = 1.f;
    blend->speed = speed;
    blend->motionID = motion;
    blend->timeCurrent = 0.f;
    blend->timeTotal = LL_GetRootMotion(motion)->GetLength();
    blend->bone_or_part = part;
    blend->channel = channel;
    blend->playing = TRUE;
    blend->stop_at_end = no_loop;
    blend->stop_at_end_callback = TRUE;
    blend->fall_at_end = no_loop && channel > 1;
    blend->Callback = callback;
    blend->CallbackParam = callback_parameter;
    // The parts of a shared motion file can name bones that this model lacks.
    for (u32 bone : definition->bones)
    {
        if (bone < bones_.size())
            attach_blend(*bones_[bone], blend);
    }
    blend_cycles_[part].push_back(blend);
    CalculateBones_Invalidate();
    return blend;
}

CBlend* R5SkeletalVisual::LL_PlayCycle(u16 part, MotionID motion, BOOL mix_in,
    PlayCallback callback, LPVOID parameter, u8 channel)
{
    CMotionDef* definition = LL_GetMotionDef(motion);
    return definition ? LL_PlayCycle(part, motion, mix_in, definition->Accrue(),
                            definition->Falloff(), definition->Speed(),
                            definition->StopAtEnd(), callback, parameter, channel)
                      : nullptr;
}

void R5SkeletalVisual::LL_CloseCycle(u16 part, u8 channel_mask)
{
    if (part >= MAX_PARTS)
        return;
    auto& cycles = blend_cycles_[part];
    for (u32 index = 0; index < cycles.size();)
    {
        CBlend* blend = cycles[index];
        if (channel_mask & (1 << blend->channel))
        {
            destroy_blend(*blend);
            cycles.erase(index);
        }
        else
            ++index;
    }
    CalculateBones_Invalidate();
}

void R5SkeletalVisual::LL_SetChannelFactor(u16 channel, float factor)
{
    if (channel < MAX_CHANNELS)
        channel_factors_[channel] = factor;
}

void R5SkeletalVisual::UpdateTracks()
{
    if (last_update_time_ == Device.dwTimeGlobal)
        return;
    const u32 elapsed = Device.dwTimeGlobal - last_update_time_;
    if (update_tracks_callback_)
    {
        IKinematicsAnimated* animated = dcast_PKinematicsAnimated();
        if (animated && (*update_tracks_callback_)(elapsed / 1000.f, *animated))
        {
            last_update_time_ = Device.dwTimeGlobal;
            CalculateBones_Invalidate();
        }
        return;
    }
    last_update_time_ = Device.dwTimeGlobal;
    LL_UpdateTracks(std::min(elapsed, 66u) / 1000.f, false, false);
}

void R5SkeletalVisual::LL_UpdateTracks(float dt, bool force, bool leave_blends)
{
    for (auto& cycles : blend_cycles_)
    {
        for (u32 index = 0; index < cycles.size();)
        {
            CBlend* blend = cycles[index];
            if (!force && blend->dwFrame == Device.dwFrame)
            {
                ++index;
                continue;
            }
            blend->dwFrame = Device.dwFrame;
            if (blend->update(dt, blend->Callback) && !leave_blends)
            {
                destroy_blend(*blend);
                cycles.erase(index);
            }
            else
                ++index;
        }
    }
    for (u32 index = 0; index < blend_fx_.size();)
    {
        CBlend* blend = blend_fx_[index];
        blend->update_time(dt);
        if (blend->blend_state() == CBlend::eAccrue)
        {
            blend->blendAmount += dt * blend->blendAccrue * blend->blendPower * blend->speed;
            if (blend->blendAmount >= blend->blendPower)
            {
                blend->blendAmount = blend->blendPower;
                blend->set_falloff_state();
            }
        }
        else
        {
            blend->blendAmount -= dt * blend->blendFalloff * blend->blendPower * blend->speed;
            if (blend->blendAmount <= 0.f)
            {
                for (CBoneData* bone : bones_)
                    detach_blend(*bone, blend);
                blend->set_free_state();
                blend_fx_.erase(index);
                continue;
            }
        }
        ++index;
    }
    CalculateBones_Invalidate();
}

MotionID R5SkeletalVisual::ID_Cycle(LPCSTR name)
{
    MotionID id = ID_Cycle_Safe(name);
    R_ASSERT3(id.valid(), "! MODEL: can't find cycle: ", name);
    return id;
}
MotionID R5SkeletalVisual::ID_Cycle_Safe(LPCSTR name)
{
    return find_motion(name, true);
}
MotionID R5SkeletalVisual::ID_Cycle(shared_str name)
{
    return ID_Cycle(name.c_str());
}
MotionID R5SkeletalVisual::ID_Cycle_Safe(shared_str name)
{
    return ID_Cycle_Safe(name.c_str());
}
CBlend* R5SkeletalVisual::PlayCycle(LPCSTR name, BOOL mix_in, PlayCallback callback,
    LPVOID parameter, u8 channel)
{
    return PlayCycle(ID_Cycle(name), mix_in, callback, parameter, channel);
}
CBlend* R5SkeletalVisual::PlayCycle(MotionID motion, BOOL mix_in, PlayCallback callback,
    LPVOID parameter, u8 channel)
{
    CMotionDef* definition = LL_GetMotionDef(motion);
    return definition ? LL_PlayCycle(definition->bone_or_part, motion, mix_in, callback, parameter,
                            channel)
                      : nullptr;
}
CBlend* R5SkeletalVisual::PlayCycle(u16 part, MotionID motion, BOOL mix_in, PlayCallback callback,
    LPVOID parameter, u8 channel, float speed)
{
    CMotionDef* definition = LL_GetMotionDef(motion);
    const float factor = fis_zero(speed) ? 1.f : speed;
    return definition ? LL_PlayCycle(part, motion, mix_in, definition->Accrue(),
                            definition->Falloff(), definition->Speed() * factor,
                            definition->StopAtEnd(), callback, parameter, channel)
                      : nullptr;
}
MotionID R5SkeletalVisual::ID_FX(LPCSTR name)
{
    MotionID id = ID_FX_Safe(name);
    R_ASSERT3(id.valid(), "! MODEL: can't find FX: ", name);
    return id;
}
MotionID R5SkeletalVisual::ID_FX_Safe(LPCSTR name)
{
    return find_motion(name, false);
}

CBlend* R5SkeletalVisual::PlayFX(MotionID motion, float power_scale)
{
    CMotionDef* definition = LL_GetMotionDef(motion);
    if (!definition || blend_fx_.size() >= MAX_BLENDED)
        return nullptr;
    const u16 root = definition->bone_or_part == BI_NONE ? root_bone_ : definition->bone_or_part;
    if (root >= bones_.size())
        return nullptr;
    CMotion* root_motion = LL_GetMotion(motion, root);
    if (!root_motion)
        return nullptr;
    CBlend* blend = create_blend();
    if (!blend)
        return nullptr;
    blend->set_accrue_state();
    blend->blendAmount = EPS_S;
    blend->blendAccrue = definition->Accrue();
    blend->blendFalloff = definition->Falloff();
    blend->blendPower = definition->Power() * power_scale;
    blend->speed = definition->Speed();
    blend->motionID = motion;
    blend->timeCurrent = 0.f;
    blend->timeTotal = root_motion->GetLength();
    blend->bone_or_part = root;
    blend->channel = 0;
    blend->playing = TRUE;
    blend->stop_at_end_callback = TRUE;
    blend->stop_at_end = FALSE;
    blend->fall_at_end = FALSE;
    std::vector<CBoneData*> stack = {bones_[root]};
    while (!stack.empty())
    {
        CBoneData* bone = stack.back();
        stack.pop_back();
        attach_blend(*bone, blend);
        stack.insert(stack.end(), bone->children.begin(), bone->children.end());
    }
    blend_fx_.push_back(blend);
    CalculateBones_Invalidate();
    return blend;
}

CBlend* R5SkeletalVisual::PlayFX(LPCSTR name, float power_scale)
{
    return PlayFX(ID_FX(name), power_scale);
}
const CPartition& R5SkeletalVisual::partitions() const
{
    R_ASSERT(partition_);
    return *partition_;
}
float R5SkeletalVisual::get_animation_length(MotionID motion)
{
    CMotionDef* definition = LL_GetMotionDef(motion);
    CMotion* root = LL_GetRootMotion(motion);
    return root ? root->GetLength() / (definition ? definition->Speed() : 1.f) : 0.f;
}

const std::vector<xray::render::r5::SkeletalSourceGeometryRecord>& R5SkeletalVisual::
    source_geometry() const noexcept
{
    return *source_geometry_;
}

const shared_str& R5SkeletalVisual::model_identity() const noexcept
{
    return model_name_;
}

bool R5SkeletalVisual::has_skeleton() const noexcept
{
    return has_skeleton_;
}

bool R5SkeletalVisual::surface_has_visible_bones(
    const xray::render::r5::SkeletalSourceGeometryRecord& source) const noexcept
{
    return source_has_visible_bone(source, visible_bones_);
}

bool R5SkeletalVisual::skin_geometry(
    const xray::render::r5::SkeletalSourceGeometryRecord& source,
    std::vector<xray::render::r5::VertexPositionTexcoord>& vertices,
    std::vector<std::uint32_t>& indices) const noexcept
{
    if (!has_skeleton_ || !bones_valid_)
        return false;

    const std::size_t first_vertex = vertices.size();
    const std::size_t first_index = indices.size();
    const bool skinned = std::visit(
        [&](const auto& geometry)
        {
            if (first_vertex > std::numeric_limits<std::uint32_t>::max() ||
                geometry.vertices.size() > std::numeric_limits<std::uint32_t>::max() - first_vertex)
            {
                return false;
            }
            try
            {
                vertices.reserve(first_vertex + geometry.vertices.size());
                indices.reserve(first_index + source.indices32.size());
                for (const auto& source_vertex : geometry.vertices)
                {
                    Fvector position;
                    if (!skin_vertex(source_vertex, bone_instances_, position))
                        return false;
                    xray::render::r5::VertexPositionTexcoord vertex;
                    vertex.position[0] = position.x;
                    vertex.position[1] = position.y;
                    vertex.position[2] = position.z;
                    vertex.texcoord[0] = source_vertex.u;
                    vertex.texcoord[1] = source_vertex.v;
                    vertices.push_back(vertex);
                }
                const std::uint32_t base_vertex = static_cast<std::uint32_t>(first_vertex);
                if (base_vertex == 0 && first_index == 0)
                    indices = source.indices32;
                else
                {
                    for (std::uint32_t source_index : source.indices32)
                        indices.push_back(base_vertex + source_index);
                }
                return true;
            }
            catch (...)
            {
                return false;
            }
        },
        source.geometry);
    if (!skinned)
    {
        vertices.resize(first_vertex);
        indices.resize(first_index);
    }
    return skinned;
}

bool R5SkeletalVisual::skin_surface_geometry(
    const xray::render::r5::SkeletalSourceGeometryRecord& source,
    std::vector<xray::render::r5::VertexDeferredModel>& vertices,
    std::vector<std::uint32_t>& indices) const noexcept
{
    if (!has_skeleton_ || !bones_valid_)
        return false;

    const std::size_t first_vertex = vertices.size();
    const std::size_t first_index = indices.size();
    const bool skinned = std::visit(
        [&](const auto& geometry)
        {
            if (first_vertex > std::numeric_limits<std::uint32_t>::max() ||
                geometry.vertices.size() > std::numeric_limits<std::uint32_t>::max() - first_vertex)
            {
                return false;
            }
            try
            {
                vertices.reserve(first_vertex + geometry.vertices.size());
                indices.reserve(first_index + source.indices32.size());
                for (const auto& source_vertex : geometry.vertices)
                {
                    xray::render::r5::VertexDeferredModel vertex = {};
                    if (!skin_surface_vertex(source_vertex, bone_instances_, vertex))
                    {
                        return false;
                    }
                    vertex.texcoord[0] = source_vertex.u;
                    vertex.texcoord[1] = source_vertex.v;
                    vertices.push_back(vertex);
                }
                const std::uint32_t base_vertex = static_cast<std::uint32_t>(first_vertex);
                if (base_vertex == 0 && first_index == 0)
                    indices = source.indices32;
                else
                {
                    for (std::uint32_t source_index : source.indices32)
                        indices.push_back(base_vertex + source_index);
                }
                return true;
            }
            catch (...)
            {
                return false;
            }
        },
        source.geometry);
    if (!skinned)
    {
        vertices.resize(first_vertex);
        indices.resize(first_index);
    }
    return skinned;
}

void R5SkeletalVisual::add_wallmark(const Fmatrix& transform, const Fvector& world_start,
    const Fvector& world_direction, const shared_str& texture, float size, float lifetime)
{
    using namespace xray::render::r5;
    CalculateBones(TRUE);
    Fmatrix inverse;
    Fvector start;
    Fvector direction;
    inverse.invert(transform);
    inverse.transform_tiny(start, world_start);
    inverse.transform_dir(direction, world_direction);

    const auto for_pickable_bones = [this](auto&& visit)
    {
        for (u16 bone = 0; bone != LL_BoneCount(); ++bone)
        {
            const CBoneData& data = LL_GetData(bone);
            if (!LL_GetBoneVisible(bone) || data.shape.flags.is(SBoneShape::sfNoPickable))
                continue;
            Fobb box;
            box.transform(data.obb, LL_GetBoneInstance(bone).mTransform);
            visit(bone, box);
        }
    };
    pick_result hit;
    hit.dist = flt_max;
    bool picked = false;
    for_pickable_bones(
        [&](u16 bone, Fobb& box)
        {
            picked = (CDB::TestRayOBB(start, direction, box) &&
                PickBone(Fidentity, hit, hit.dist, start, direction, bone)) || picked;
        });
    if (!picked)
        return;

    Fvector contact;
    contact.mad(start, direction, hit.dist);
    Fsphere sphere;
    sphere.set(contact, size);
    std::vector<u16> bones;
    for_pickable_bones(
        [&](u16 bone, Fobb& box)
        {
            if (CDB::TestSphereOBB(sphere, box))
                bones.push_back(bone);
        });
    Fvector normal;
    normal.sub(hit.normal, direction).normalize();
    const Fmatrix projection = r5_wallmark_projection(
        contact, normal, .9f * size, ::Random.randF(deg2rad(-20.f), deg2rad(20.f)));

    decltype(wallmarks_)::Mark mark;
    mark.texture = texture;
    mark.center = {contact.x, contact.y, contact.z};
    mark.start_time = Device.fTimeGlobal;
    mark.lifetime = lifetime;
    for (std::size_t surface = 0; surface != source_geometry_->size(); ++surface)
    {
        std::visit(
            [&](const auto& geometry)
            {
                const auto& vertices = geometry.vertices;
                const auto& indices = geometry.indices;
                for (std::size_t first = 0; first + 2 < indices.size(); first += 3)
                {
                    Fvector triangle[3];
                    bool near_mark = false;
                    bool valid = true;
                    for (std::size_t corner = 0; corner != 3; ++corner)
                    {
                        const u16 index = indices[first + corner];
                        valid = valid && index < vertices.size();
                        near_mark = near_mark || (valid &&
                            std::ranges::any_of(bones, [&](u16 bone)
                                { return geometry_has_bone(vertices[index], bone); }));
                    }
                    if (!valid || !near_mark)
                        continue;
                    for (std::size_t corner = 0; corner != 3; ++corner)
                        valid = valid && skin_vertex(vertices[indices[first + corner]],
                            bone_instances_, triangle[corner]);
                    Fvector triangle_normal;
                    triangle_normal.mknormal(triangle[0], triangle[1], triangle[2]);
                    if (!valid || triangle_normal.dotproduct(normal) < EPS ||
                        !CDB::TestSphereTri(contact, size, triangle))
                    {
                        continue;
                    }
                    for (std::size_t corner = 0; corner != 3; ++corner)
                    {
                        mark.vertices.push_back({surface, indices[first + corner],
                            r5_wallmark_uv(projection, triangle[corner])});
                    }
                }
            },
            (*source_geometry_)[surface].geometry);
    }
    wallmarks_.add(std::move(mark));
}

void R5SkeletalVisual::collect_wallmarks(const Fmatrix& transform,
    std::vector<xray::render::r5::R5WallmarkBatch<shared_str>>& batches)
{
    using namespace xray::render::r5;
    wallmarks_.remove_expired(Device.fTimeGlobal);
    for (const auto& mark : wallmarks_.marks())
    {
        const float age = r5_wallmark_age(mark, Device.fTimeGlobal);
        std::vector<R5CanonicalVertex>& vertices = r5_wallmark_batch(batches, mark.texture);
        const std::size_t first = vertices.size();
        for (const SkeletalWallmarkVertex& source : mark.vertices)
        {
            Fvector position;
            const bool skinned = std::visit(
                [&](const auto& geometry)
                { return skin_vertex(geometry.vertices[source.vertex], bone_instances_, position); },
                (*source_geometry_)[source.surface].geometry);
            if (!skinned)
            {
                vertices.resize(first);
                break;
            }
            transform.transform_tiny(position);
            vertices.push_back(r5_wallmark_vertex(
                {position.x, position.y, position.z}, source.uv, age));
        }
    }
}
