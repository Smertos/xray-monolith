#include "../../xrEngine/stdafx.h"
#include "R5Portals.h"

#include "R5Occlusion.h"

#include <algorithm>
#include <array>

namespace xray::render::r5
{
namespace
{
constexpr std::size_t MaximumViews = 512;

struct PortalWalk
{
    const R5PortalCamera& camera;
    std::span<const std::unique_ptr<R5LevelSector>> sectors;
    std::span<const R5LevelPortal> portals;
    std::span<const u16> portals_at_camera;
    const R5Occlusion& occlusion;
    std::vector<R5VisibleSector>& result;
    std::vector<u16> path;

    bool enter(u32 sector, const CFrustum& frustum)
    {
        if (result.size() == MaximumViews)
            return false;
        result.push_back({sector, frustum});
        return std::ranges::all_of(sectors[sector]->portals,
            [&](u16 portal) { return look_through(portal, sector, frustum); });
    }

    bool look_through(u16 index, u32 from, const CFrustum& frustum)
    {
        const R5LevelPortal& portal = portals[index];
        // R4 enters each portal once in a frame. Two doors can show the same portal, so
        // here only the way to it matters.
        if (portal.vertices.size() < 3 || std::ranges::contains(path, index))
            return true;
        const u32 other = portal.sector_front == from ? portal.sector_back : portal.sector_front;
        if (std::ranges::contains(portals_at_camera, index))
            return continue_in(other, frustum, index);
        const u32 next = portal.plane.classify(camera.position) > 0.f ? portal.sector_back :
            portal.sector_front;
        Fvector center = portal.sphere.P;
        // The view of the camera's own sector is complete already.
        if (next == from || next == camera.sector ||
            !frustum.testSphere_dirty(center, portal.sphere.R))
            return true;
        sPoly source;
        sPoly clipped;
        for (const Fvector& corner : portal.vertices)
            source.push_back(corner);
        sPoly* const seen = frustum.ClipPoly(source, clipped);
        if (!seen)
            return true;
        std::array<R5Occlusion::Point, FRUSTUM_SAFE> corners;
        const std::size_t count = std::min<std::size_t>(seen->size(), corners.size());
        for (std::size_t corner = 0; corner != count; ++corner)
            corners[corner] = {(*seen)[corner].x, (*seen)[corner].y, (*seen)[corner].z};
        if (!occlusion.visible(std::span(corners).first(count)))
            return true;
        Fvector normal = portal.plane.n;
        Fvector position = camera.position;
        Fmatrix view_projection = camera.view_projection;
        CFrustum behind;
        behind.CreateFromPortal(seen, normal, position, view_projection);
        return continue_in(next, behind, index);
    }

    bool continue_in(u32 sector, const CFrustum& frustum, u16 portal)
    {
        if (sector >= sectors.size() || !sectors[sector])
            return true;
        path.push_back(portal);
        const bool complete = enter(sector, frustum);
        path.pop_back();
        return complete;
    }
};

// Whether any way through the portals leads from a sector to another one.
std::vector<bool> connected_sectors(u32 start,
    std::span<const std::unique_ptr<R5LevelSector>> sectors, std::span<const R5LevelPortal> portals)
{
    std::vector<bool> connected(sectors.size());
    std::vector<u32> waiting = {start};
    connected[start] = true;
    while (!waiting.empty())
    {
        const u32 from = waiting.back();
        waiting.pop_back();
        for (const u16 index : sectors[from]->portals)
        {
            const R5LevelPortal& portal = portals[index];
            if (portal.vertices.size() < 3)
                continue;
            for (const u32 next : {portal.sector_front, portal.sector_back})
            {
                if (next >= sectors.size() || !sectors[next] || connected[next])
                    continue;
                connected[next] = true;
                waiting.push_back(next);
            }
        }
    }
    return connected;
}
} // namespace

bool r5_visible_sectors(const R5PortalCamera& camera,
    std::span<const std::unique_ptr<R5LevelSector>> sectors,
    std::span<const R5LevelPortal> portals, std::span<const u16> portals_at_camera,
    const R5Occlusion& occlusion, std::vector<R5VisibleSector>& result)
{
    result.clear();
    if (camera.sector >= sectors.size() || !sectors[camera.sector])
        return false;
    PortalWalk walk{camera, sectors, portals, portals_at_camera, occlusion, result, {}};
    if (!walk.enter(camera.sector, camera.frustum))
        return false;
    // Some levels have sectors without a way to them, such as a carpet on a wall of
    // l01_escape. Nothing tells when they are hidden. A camera above one of them, such as
    // a barrel, counts as inside it, and must see the rest of the level.
    const std::vector<bool> connected = connected_sectors(camera.sector, sectors, portals);
    for (u32 sector = 0; sector != sectors.size(); ++sector)
    {
        if (!connected[sector] && sectors[sector])
            result.push_back({sector, camera.frustum});
    }
    return true;
}

bool r5_lights_visible_sector(const Fsphere& light, float wind,
    std::span<const std::unique_ptr<R5LevelSector>> sectors,
    std::span<const R5VisibleSector> visible)
{
    // For grass and marks on the walls, which can stick out, and for portals that are a
    // little smaller than their opening.
    constexpr float Room = 1.f;
    return std::ranges::any_of(visible, [&](const R5VisibleSector& view) {
        const R5LevelSector& sector = *sectors[view.sector];
        Fvector center = light.P;
        if (!view.frustum.testSphere_dirty(center, light.R + Room))
            return false;
        const float reach = light.R + Room + sector.sway * wind;
        const Fvector outside = {
            std::max({sector.bounds.min.x - center.x, center.x - sector.bounds.max.x, 0.f}),
            std::max({sector.bounds.min.y - center.y, center.y - sector.bounds.max.y, 0.f}),
            std::max({sector.bounds.min.z - center.z, center.z - sector.bounds.max.z, 0.f})};
        return outside.square_magnitude() <= reach * reach;
    });
}
} // namespace xray::render::r5
