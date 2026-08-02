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

bool canonicalize_r5_gameplay_vertex(VertexLayout layout,
    const std::byte* source, R5CanonicalVertex& vertex) noexcept
{
    vertex = {};
    std::array<float, 3> unpacked_normal = {0, 1, 0};
    float hemi = 1.f;
    if (!source || layout.stride == 0 || !layout.attributes ||
        layout.attribute_count == 0)
    {
        return false;
    }
    const std::span attributes(layout.attributes, layout.attribute_count);
    if (std::ranges::any_of(attributes, [layout](const VertexAttribute& attribute) {
            const std::uint32_t size = vertex_format_size(attribute.format);
            return size == 0 || attribute.offset > layout.stride ||
                size > layout.stride - attribute.offset;
        }))
    {
        return false;
    }
    const auto find_attribute = [&](VertexSemantic semantic,
                                    std::uint8_t semantic_index = 0) {
        return std::ranges::find_if(attributes,
            [&](const VertexAttribute& attribute) {
                return attribute.semantic == semantic &&
                    attribute.semantic_index == semantic_index;
            });
    };
    const auto position = find_attribute(VertexSemantic::Position);
    if (position == attributes.end() ||
        (position->format != VertexFormat::Float32x3 &&
            position->format != VertexFormat::Float32x4))
    {
        return false;
    }
    std::memcpy(vertex.position.data(), source + position->offset,
        sizeof(vertex.position));

    const auto normal = find_attribute(VertexSemantic::Normal);
    if (normal != attributes.end())
    {
        if (normal->format == VertexFormat::Float32x3 ||
            normal->format == VertexFormat::Float32x4)
        {
            std::memcpy(unpacked_normal.data(), source + normal->offset,
                sizeof(unpacked_normal));
            if (normal->format == VertexFormat::Float32x4)
                std::memcpy(&hemi, source + normal->offset + sizeof(unpacked_normal), sizeof(hemi));
        }
        else if (normal->format == VertexFormat::Rgba8Unorm)
        {
            std::uint32_t packed = 0;
            std::memcpy(&packed, source + normal->offset, sizeof(packed));
            constexpr float unpack = 2.f / 255.f;
            unpacked_normal = {
                static_cast<float>((packed >> 16) & 0xffu) * unpack - 1.f,
                static_cast<float>((packed >> 8) & 0xffu) * unpack - 1.f,
                static_cast<float>(packed & 0xffu) * unpack - 1.f,
            };
            hemi = static_cast<float>((packed >> 24) & 0xffu) / 255.f;
        }
    }
    const float normal_length_squared =
        unpacked_normal[0] * unpacked_normal[0] +
        unpacked_normal[1] * unpacked_normal[1] +
        unpacked_normal[2] * unpacked_normal[2];
    if (std::isfinite(normal_length_squared) && normal_length_squared > 1e-12f)
    {
        const float inverse_length = 1.f / std::sqrt(normal_length_squared);
        for (float& component : unpacked_normal)
            component *= inverse_length;
    }
    else
        unpacked_normal = {0, 1, 0};
    const auto pack_snorm = [](float value) {
        return static_cast<std::uint32_t>(
            std::clamp(value * .5f + .5f, 0.f, 1.f) * 255.f + .5f);
    };
    const std::uint32_t packed_hemi = static_cast<std::uint32_t>(
        std::clamp(hemi, 0.f, 1.f) * 255.f + .5f);
    vertex.normal_hemi = pack_snorm(unpacked_normal[0]) |
        (pack_snorm(unpacked_normal[1]) << 8U) |
        (pack_snorm(unpacked_normal[2]) << 16U) |
        (packed_hemi << 24U);

    const auto texcoord = find_attribute(VertexSemantic::TexCoord);
    if (texcoord != attributes.end())
    {
        if (texcoord->format == VertexFormat::Float32x2)
        {
            std::memcpy(vertex.uv0.data(), source + texcoord->offset,
                sizeof(vertex.uv0));
        }
        else if (texcoord->format == VertexFormat::Sint16x2 ||
            texcoord->format == VertexFormat::Sint16x4)
        {
            std::array<std::int16_t, 2> packed = {};
            std::memcpy(packed.data(), source + texcoord->offset,
                sizeof(packed));
            const auto packed_alpha = [&](VertexSemantic semantic) {
                const auto attribute = find_attribute(semantic);
                if (attribute == attributes.end() ||
                    attribute->format != VertexFormat::Rgba8Unorm)
                {
                    return 0.f;
                }
                std::uint32_t value = 0;
                std::memcpy(&value, source + attribute->offset, sizeof(value));
                return static_cast<float>((value >> 24) & 0xffu) / 255.f;
            };
            constexpr float base_scale = 32.f / 32768.f;
            vertex.uv0 = {
                (static_cast<float>(packed[0]) +
                    packed_alpha(VertexSemantic::Tangent)) * base_scale,
                (static_cast<float>(packed[1]) +
                    packed_alpha(VertexSemantic::Binormal)) * base_scale,
            };
        }
    }
    return std::ranges::all_of(vertex.position,
               [](float value) { return std::isfinite(value); }) &&
        std::ranges::all_of(vertex.uv0,
            [](float value) { return std::isfinite(value); });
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
