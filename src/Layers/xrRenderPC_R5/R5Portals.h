#pragma once

#include "../../xrCDB/Frustum.h"
#include "../../xrEngine/Render.h"

#include <memory>
#include <span>
#include <vector>

class R5RenderVisual;

namespace xray::render::r5
{
class R5Occlusion;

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
    // The place of the root in the nodes of the level.
    std::size_t first_node = 0;
    std::vector<u16> portals;
    // Holds all that belongs to it, also the pictures of distant trees.
    Fbox bounds;
    // How far the wind moves its trees; see r5_tree_sway.
    float sway = 0.f;
    // Large enough to be the part of the level under the open sky.
    bool open_air = false;
};

// A part of the picture that shows a sector. A sector can have several.
struct R5VisibleSector
{
    u32 sector = 0;
    CFrustum frustum;
};

struct R5PortalCamera
{
    Fvector position;
    Fmatrix view_projection;
    CFrustum frustum;
    // Where the camera is.
    u32 sector = 0;
};

// Finds the sectors that a camera sees through the portals, as CPortalTraverser of R4.
// R4 also leaves out small and flat portals, and hides them behind fog. R5 has no such
// fog, so it looks through them. A portal at the camera shows both of its sides, because
// the sector of the camera can change a little before or behind it. A sector without a way
// to it is always visible, although R4 never draws it. Returns false if there are too
// many views.
bool r5_visible_sectors(const R5PortalCamera& camera,
    std::span<const std::unique_ptr<R5LevelSector>> sectors,
    std::span<const R5LevelPortal> portals, std::span<const u16> portals_at_camera,
    const R5Occlusion& occlusion, std::vector<R5VisibleSector>& result);

// Whether a light can reach a part of the level that the picture shows. "light" holds all
// that it lights. The camera draws only what belongs to a visible sector, and only in the
// view through the portals. Doors are no part of this: they move, and their portals stay.
bool r5_lights_visible_sector(const Fsphere& light, float wind,
    std::span<const std::unique_ptr<R5LevelSector>> sectors,
    std::span<const R5VisibleSector> visible);
} // namespace xray::render::r5
