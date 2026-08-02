#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
inline constexpr std::uint32_t R5GameplayInvalidIndex = 0xffffffffU;
inline constexpr std::uint32_t R5GameplayMaxDraws = 65'536U;

enum class R5GameplayShaderFamily : std::uint32_t
{
    RigidOpaque,
    RigidAlphaTest,
    SkinnedOpaque,
    SkinnedAlphaTest,
    Tree,
    Terrain,
    Hud,
};

// CPU mirrors of common/abi_types.hlsl. These are uploaded without repacking.
struct R5GpuInstanceRecord
{
    std::array<float, 4> world_row0 = {};
    std::array<float, 4> world_row1 = {};
    std::array<float, 4> world_row2 = {};
    std::array<float, 4> previous_world_row0 = {};
    std::array<float, 4> previous_world_row1 = {};
    std::array<float, 4> previous_world_row2 = {};
    std::uint32_t material_index = R5GameplayInvalidIndex;
    std::uint32_t skin_palette_offset = R5GameplayInvalidIndex;
    std::uint32_t flags = 0;
    std::uint32_t padding = 0;
};

struct R5GpuDrawRecord
{
    std::uint32_t geometry_index = R5GameplayInvalidIndex;
    std::uint32_t instance_index = R5GameplayInvalidIndex;
    std::uint32_t material_index = R5GameplayInvalidIndex;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::uint32_t vertex_offset = 0;
    std::uint32_t family_index = 0;
    std::uint32_t flags = 0;
};

struct R5GpuIndirectDraw
{
    std::uint32_t vertex_count = 0;
    std::uint32_t instance_count = 0;
    std::uint32_t first_vertex = 0;
    std::uint32_t first_instance = 0;
};

struct R5GameplayDrawInput
{
    std::uint32_t geometry_index = R5GameplayInvalidIndex;
    std::uint32_t material_index = R5GameplayInvalidIndex;
    std::array<float, 16> world = {};
    std::array<float, 16> previous_world = {};
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::int32_t vertex_offset = 0;
    R5GameplayShaderFamily family = R5GameplayShaderFamily::RigidOpaque;
    std::uint32_t flags = 0;
    std::uint32_t skin_palette_offset = R5GameplayInvalidIndex;
};

struct R5GameplaySceneSnapshot
{
    std::vector<R5GpuInstanceRecord> instances;
    std::vector<R5GpuDrawRecord> draws;
    // Dense fallback commands. The cull node overwrites/compacts these before
    // graphics consumes them; keeping them here makes empty/culling-disabled
    // frames deterministic.
    std::vector<R5GpuIndirectDraw> indirect_draws;
};

bool build_r5_gameplay_scene_snapshot(
    std::span<const R5GameplayDrawInput> inputs,
    R5GameplaySceneSnapshot& snapshot, std::string& diagnostics);
} // namespace xray::render::r5

static_assert(sizeof(xray::render::r5::R5GpuInstanceRecord) == 112);
static_assert(sizeof(xray::render::r5::R5GpuDrawRecord) == 32);
static_assert(sizeof(xray::render::r5::R5GpuIndirectDraw) == 16);
