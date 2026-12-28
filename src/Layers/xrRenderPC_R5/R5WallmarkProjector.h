#pragma once

#include "R5Wallmarks.h"

#ifndef XR_MODULES
#include "../../xrCDB/Frustum.h"
#include "../../xrCDB/xr_collide_defs.h"
#endif

class IWallMarkArray;

namespace xray::render::r5
{
// One random texture of the array, or an empty string.
shared_str r5_random_wallmark_texture(IWallMarkArray& array);

// Maps a point on the mark to texture coordinates in xy: -1..1 spans the
// texture. The normal points away from the surface.
Fmatrix r5_wallmark_projection(
    const Fvector& contact, const Fvector& normal, float size, float rotation);

inline std::array<float, 2> r5_wallmark_uv(const Fmatrix& projection, const Fvector& position)
{
    Fvector projected;
    projection.transform_tiny(projected, position);
    return {(1.f + projected.x) * .5f, (1.f - projected.y) * .5f};
}

// Clips the static collision mesh around a contact point to the square of a
// mark. Follows connected triangles that face the same way as the first one.
class R5WallmarkProjector final
{
public:
    // The rotation is in degrees. Returns false when nothing remains.
    bool project(CDB::TRI& hit, const Fvector* level_vertices, const Fvector& contact,
        float size, float rotation, std::vector<R5WallmarkVertex>& vertices);

private:
    xrXRC query_;
    CDB::Collector collector_;
    xr_vector<u32> adjacency_;
    std::vector<u32> pending_;
};
} // namespace xray::render::r5
