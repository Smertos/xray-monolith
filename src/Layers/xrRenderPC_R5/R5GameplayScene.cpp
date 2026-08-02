#include "R5GameplayScene.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace xray::render::r5
{
namespace
{
bool finite_matrix(const std::array<float, 16>& matrix)
{
    for (float value : matrix)
    {
        if (!std::isfinite(value))
            return false;
    }
    return true;
}

bool finite_bounding_sphere(const std::array<float, 4>& sphere)
{
    return std::ranges::all_of(sphere,
        [](float value) { return std::isfinite(value); }) &&
        sphere[3] >= -1.f;
}

void pack_affine_rows(const std::array<float, 16>& matrix,
    std::array<float, 4>& row0, std::array<float, 4>& row1,
    std::array<float, 4>& row2)
{
    // X-Ray matrices transform row vectors and store translation in row 3.
    // The shader consumes three transposed affine rows (basis + translation).
    row0 = {matrix[0], matrix[4], matrix[8], matrix[12]};
    row1 = {matrix[1], matrix[5], matrix[9], matrix[13]};
    row2 = {matrix[2], matrix[6], matrix[10], matrix[14]};
}
} // namespace

void store_r5_gameplay_matrix(const float* row_vector_matrix,
    std::array<float, 16>& shader_matrix) noexcept
{
    for (std::size_t row = 0; row != 4; ++row)
    {
        for (std::size_t column = 0; column != 4; ++column)
        {
            shader_matrix[row * 4 + column] =
                row_vector_matrix[column * 4 + row];
        }
    }
}

bool build_r5_gameplay_scene_snapshot(
    std::span<const R5GameplayDrawInput> inputs,
    R5GameplaySceneSnapshot& snapshot, std::string& diagnostics)
{
    diagnostics.clear();
    R5GameplaySceneSnapshot candidate;
    candidate.instances.reserve(inputs.size());
    candidate.draws.reserve(inputs.size());
    candidate.indirect_draws.reserve(inputs.size());

    if (inputs.size() > std::numeric_limits<std::uint32_t>::max())
    {
        diagnostics = "Gameplay scene contains more than 32-bit draw indices";
        return false;
    }

    for (std::size_t index = 0; index != inputs.size(); ++index)
    {
        const R5GameplayDrawInput& input = inputs[index];
        if (input.geometry_index == R5GameplayInvalidIndex ||
            input.index_count == 0)
        {
            diagnostics = "Gameplay draw " + std::to_string(index) +
                " has no geometry or indices";
            return false;
        }
        if (!finite_matrix(input.world) ||
            !finite_matrix(input.previous_world) ||
            !finite_bounding_sphere(input.bounding_sphere))
        {
            diagnostics = "Gameplay draw " + std::to_string(index) +
                " has a non-finite transform or invalid bounds";
            return false;
        }

        R5GpuInstanceRecord instance;
        pack_affine_rows(input.world, instance.world_row0,
            instance.world_row1, instance.world_row2);
        pack_affine_rows(input.previous_world,
            instance.previous_world_row0, instance.previous_world_row1,
            instance.previous_world_row2);
        instance.bounding_sphere = input.bounding_sphere;
        instance.material_index = input.material_index;
        instance.skin_palette_offset = input.skin_palette_offset;
        instance.flags = input.flags;
        candidate.instances.push_back(instance);

        const std::uint32_t draw_index = static_cast<std::uint32_t>(index);
        const std::uint32_t vertex_offset =
            std::bit_cast<std::uint32_t>(input.vertex_offset);
        candidate.draws.push_back({input.geometry_index, draw_index,
            input.material_index, input.first_index, input.index_count,
            vertex_offset, static_cast<std::uint32_t>(input.family),
            input.flags});
        candidate.indirect_draws.push_back({input.index_count, 1,
            0, draw_index});
    }

    snapshot = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
