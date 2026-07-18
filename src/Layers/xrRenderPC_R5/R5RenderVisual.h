#pragma once

#include "../../Include/xrRender/RenderVisual.h"
#include "../../xrEngine/vis_common.h"
#include "R5DrawPacket.h"

#include <cstdint>
#include <memory>

class R5RenderInterface;

namespace xray::render::r5
{
struct GeometryOwnerToken
{
    std::uint64_t identity = 0;
    std::uint32_t generation = 0;
};

constexpr bool operator==(GeometryOwnerToken left, GeometryOwnerToken right) noexcept
{
    return left.identity == right.identity && left.generation == right.generation;
}

constexpr bool operator!=(GeometryOwnerToken left, GeometryOwnerToken right) noexcept { return !(left == right); }
constexpr bool valid_owner_token(GeometryOwnerToken token) noexcept
{
    return token.identity != 0 && token.generation != 0;
}

class SampledOpaqueMaterialRecord final
{
public:
    SampledOpaqueMaterialRecord(const SampledOpaqueMaterialRecord&) = delete;
    SampledOpaqueMaterialRecord& operator=(const SampledOpaqueMaterialRecord&) = delete;

    GeometryOwnerToken owner() const noexcept;
    SampledOpaqueMaterialHandle handle() const noexcept;
    TextureHandle texture() const noexcept;
    WorldPipelineHandle pipeline() const noexcept;
    const SampledImageInfo& image() const noexcept;

private:
    friend class ::R5RenderInterface;

    SampledOpaqueMaterialRecord(GeometryOwnerToken owner, SampledOpaqueMaterialHandle handle,
        TextureHandle texture, WorldPipelineHandle pipeline, const SampledImageInfo& image) noexcept;

    const GeometryOwnerToken owner_;
    const SampledOpaqueMaterialHandle handle_;
    const TextureHandle texture_;
    const WorldPipelineHandle pipeline_;
    const SampledImageInfo image_;
};

class GeometryRecord final
{
public:
    GeometryRecord(const GeometryRecord&) = delete;
    GeometryRecord& operator=(const GeometryRecord&) = delete;

    GeometryOwnerToken owner() const noexcept;
    MeshHandle mesh() const noexcept;
    WorldPipelineHandle pipeline() const noexcept;
    WorldDrawKind draw_kind() const noexcept;
    WorldTopology topology() const noexcept;
    SampledOpaqueMaterialHandle material_handle() const noexcept;
    const std::shared_ptr<const SampledOpaqueMaterialRecord>& material() const noexcept;
    const GeometrySlice& slice() const noexcept;
    const GeometryBounds& bounds() const noexcept;

private:
    friend class ::R5RenderInterface;

    GeometryRecord(GeometryOwnerToken owner, MeshHandle mesh, WorldPipelineHandle pipeline,
        const GeometrySlice& slice, const GeometryBounds& bounds) noexcept;
    GeometryRecord(GeometryOwnerToken owner, MeshHandle mesh,
        std::shared_ptr<const SampledOpaqueMaterialRecord> material,
        const GeometrySlice& slice, const GeometryBounds& bounds) noexcept;

    const GeometryOwnerToken owner_;
    const MeshHandle mesh_;
    const WorldPipelineHandle pipeline_;
    const WorldDrawKind draw_kind_;
    const WorldTopology topology_ = WorldTopology::TriangleList;
    const std::shared_ptr<const SampledOpaqueMaterialRecord> material_;
    const GeometrySlice slice_;
    const GeometryBounds bounds_;
};
} // namespace xray::render::r5

class R5RenderVisual final : public IRenderVisual
{
public:
    R5RenderVisual(R5RenderInterface& owner, xray::render::r5::GeometryOwnerToken owner_token,
        std::shared_ptr<const xray::render::r5::GeometryRecord> geometry) noexcept;
    ~R5RenderVisual() override;

    R5RenderVisual(const R5RenderVisual&) = delete;
    R5RenderVisual& operator=(const R5RenderVisual&) = delete;

    vis_data& _BCL getVisData() override;
    u32 getType() override;
#ifdef DEBUG
    shared_str _BCL getDebugName() override;
#endif

    R5RenderInterface& owner() const noexcept;
    xray::render::r5::GeometryOwnerToken owner_token() const noexcept;
    const std::shared_ptr<const xray::render::r5::GeometryRecord>& geometry() const noexcept;
    bool belongs_to(const R5RenderInterface& owner,
        xray::render::r5::GeometryOwnerToken owner_token) const noexcept;

private:
    friend class R5RenderInterface;

    bool release_geometry(const R5RenderInterface& owner,
        xray::render::r5::GeometryOwnerToken owner_token) noexcept;
    void detach_owner() noexcept;

    R5RenderInterface* owner_ = nullptr;
    xray::render::r5::GeometryOwnerToken owner_token_;
    std::shared_ptr<const xray::render::r5::GeometryRecord> geometry_;
    vis_data visibility_ = {};
};
