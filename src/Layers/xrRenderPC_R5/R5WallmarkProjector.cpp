#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.cdb4;
import xr.core;
import xr.r54;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5WallmarkProjector.h"

#include "../../xrEngine/IGame_Level.h"
#endif

namespace xray::render::r5
{
Fmatrix r5_wallmark_projection(
    const Fvector& contact, const Fvector& normal, float size, float rotation)
{
    Fvector at;
    Fvector up;
    Fvector right;
    Fvector axis;
    at.sub(contact, normal);
    axis.set(0.f, 1.f, 0.f);
    if (_abs(normal.y) > .99f)
        axis.set(1.f, 0.f, 0.f);
    right.crossproduct(axis, normal);
    up.crossproduct(normal, right);
    Fmatrix projection;
    Fmatrix transform;
    projection.build_camera(contact, at, up);
    transform.scale(1.f / size, 1.f / size, 1.f / size);
    projection.mulA_43(transform);
    transform.rotateZ(rotation);
    projection.mulA_43(transform);
    return projection;
}

bool R5WallmarkProjector::project(CDB::TRI& hit, const Fvector* level_vertices,
    const Fvector& contact, float size, float rotation,
    std::vector<R5WallmarkVertex>& vertices)
{
    // The collector indexes its faces with 16 bits.
    constexpr u32 max_triangles = 16'384;
    Fvector extent;
    extent.set(size * 2.5f, size * 2.5f, size * 2.5f);
    query_.box_options(CDB::OPT_FULL_TEST);
    query_.box_query(g_pGameLevel->ObjectSpace.GetStaticModel(), contact, extent);
    const u32 found = query_.r_count();
    if (found == 0 || found > max_triangles)
        return false;
    CDB::TRI* const level_triangles = g_pGameLevel->ObjectSpace.GetStaticTris();
    const auto add_face = [&](const CDB::TRI& triangle)
    {
        collector_.add_face_packed_D(level_vertices[triangle.verts[0]],
            level_vertices[triangle.verts[1]], level_vertices[triangle.verts[2]], 0);
    };
    collector_.clear();
    add_face(hit);
    for (u32 index = 0; index != found; ++index)
    {
        const CDB::TRI& triangle = level_triangles[query_.r_begin()[index].id];
        if (&triangle != &hit)
            add_face(triangle);
    }
    collector_.calc_adjacency(adjacency_);

    Fvector normal;
    normal.mknormal(level_vertices[hit.verts[0]], level_vertices[hit.verts[1]],
        level_vertices[hit.verts[2]]);
    Fmatrix projection =
        r5_wallmark_projection(contact, normal, size, deg2rad(rotation));
    CFrustum clipper;
    clipper.CreateFromMatrix(projection, FRUSTUM_P_LRTB);

    vertices.clear();
    pending_.assign(1, 0);
    while (!pending_.empty())
    {
        const u32 face = pending_.back();
        pending_.pop_back();
        CDB::TRI& triangle = collector_.getT()[face];
        if (triangle.dummy)
            continue;
        triangle.dummy = 0xffffffff;
        const Fvector* const positions = collector_.getV();
        sPoly source;
        sPoly clipped;
        for (const u32 vertex : triangle.verts)
            source.push_back(positions[vertex]);
        const sPoly* const polygon = clipper.ClipPoly(source, clipped);
        if (!polygon)
            continue;
        for (u32 corner = 2; corner < polygon->size(); ++corner)
        {
            for (const u32 index : {0u, corner - 1, corner})
            {
                const Fvector& position = (*polygon)[index];
                vertices.push_back({{position.x, position.y, position.z},
                    r5_wallmark_uv(projection, position)});
            }
        }
        for (u32 edge = 0; edge != 3; ++edge)
        {
            const u32 neighbour = adjacency_[3 * face + edge];
            if (neighbour == 0xffffffff)
                continue;
            const CDB::TRI& other = collector_.getT()[neighbour];
            Fvector other_normal;
            other_normal.mknormal(positions[other.verts[0]], positions[other.verts[1]],
                positions[other.verts[2]]);
            constexpr float cosine_88_degrees = 0.034899f;
            if (other_normal.dotproduct(normal) >= cosine_88_degrees)
                pending_.push_back(neighbour);
        }
    }
    return vertices.size() >= 3;
}
} // namespace xray::render::r5
