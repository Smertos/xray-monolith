#include "R5GameplayScene.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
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

R5DrawRange r5_stream_draws(std::span<const R5SceneDraw> draws,
    R5OrderedStream stream) noexcept
{
    const auto range = std::ranges::equal_range(draws, stream, {},
        [](const R5SceneDraw& draw) { return r5_draw_stream(draw.flags); });
    return {static_cast<std::uint32_t>(range.begin() - draws.begin()),
        static_cast<std::uint32_t>(range.end() - draws.begin())};
}

void store_r4_wet_surfaces(const R5WetSurfaces& settings, const R5WetMap& map,
    const std::optional<R5WetMap::Cell>& cell, R5GpuFrameData& frame) noexcept
{
    frame.wet_surfaces = {};
    if (settings.rain_density <= 0.f)
        return;
    // R4 blurs four texels of its map, which reaches around the view.
    const float up = std::tan(settings.field_of_view * .5f);
    const float side = std::tan(settings.field_of_view / settings.aspect * .5f);
    const float radius = settings.far_distance * (1.f + up * up + side * side) * .5f;
    const float blur = 4.f * 2.f * radius / static_cast<float>(settings.map_size);
    // All cells have the same depth, which holds each level.
    constexpr float top = 2000.f;
    constexpr float range = 3000.f;
    constexpr float half = R5WetMap::CellExtent * .5f;
    const R5WetMap::Cell drawn = cell.value_or(R5WetMap::Cell{});
    const auto center = [](int coordinate) {
        return (static_cast<float>(coordinate) + .5f) * R5WetMap::CellExtent;
    };
    frame.wet_view_projection = {
        1.f / half, 0.f, 0.f, -center(drawn.x) / half,
        0.f, 0.f, 1.f / half, -center(drawn.z) / half,
        0.f, -1.f / range, 0.f, top / range,
        0.f, 0.f, 0.f, 1.f};
    // The bias of R4 is 0.0001 of a range of 3,000 m.
    frame.wet_surfaces = {settings.rain_density, 0.f, blur, .3f / range};
    frame.wet_cells = {static_cast<float>(map.first().x), static_cast<float>(map.first().z),
        static_cast<float>(map.valid_places()), 0.f};
}

std::array<float, 4> R5ExposureFeedback::advance(
    const R5ExposureSettings& settings, float time_delta, bool at_once) noexcept
{
    const std::array<float, 4> previous = parameters_;
    weight_ = .9f * weight_ + .1f * time_delta * settings.adaptation;
    parameters_ = {std::lerp(1.f, settings.middle_gray, settings.amount),
        settings.amount, std::lerp(1.f, settings.low_luminance, settings.amount),
        at_once ? 1.f : weight_};
    return previous;
}

std::array<float, 4> r5_screen_sprite(const std::array<float, 16>& view_projection,
    const std::array<float, 3>& center, const std::array<float, 3>& right,
    const std::array<float, 3>& up) noexcept
{
    // The shader matrix multiplies a column vector.
    const auto row = [&](std::size_t index, const std::array<float, 3>& vector) {
        const float* values = view_projection.data() + index * 4;
        return values[0] * vector[0] + values[1] * vector[1] + values[2] * vector[2];
    };
    const float w = row(3, center) + view_projection[15];
    if (!(w > 0.f))
        return {};
    return {(row(0, center) + view_projection[3]) / w,
        (row(1, center) + view_projection[7]) / w, row(0, right) / w, row(1, up) / w};
}

void store_r4_corrections(const R5PictureSettings& settings, float aspect,
    R5GpuFrameData& frame) noexcept
{
    frame.image_corrections = {settings.exposure, settings.gamma, settings.saturation,
        settings.film_curve ? 1.f : 0.f};
    std::ranges::copy(settings.color_grading, frame.color_grading.begin());
    std::ranges::copy(settings.vignette, frame.vignette.begin());
    std::copy_n(settings.film.begin(), 4, frame.film_curve[0].begin());
    frame.film_curve[1] = {
        settings.film[4], settings.film[5], settings.film_white, settings.film_exposure};
    frame.film_gamma_and_bloom = {settings.film_gamma, settings.bloom_threshold, 0.f, 0.f};

    // R4 CalcGauss_wave: a wide and a narrow curve over 15 taps, of which
    // bloom_filter.ps reads only the first eight.
    float white = 1.f, white_alpha = std::clamp(3.f - settings.bloom_threshold, 0.f, 1.f);
    for (std::size_t pass = 0; pass != 2; ++pass)
    {
        // The second pass keeps the glow round on a wide screen.
        const float radius = settings.bloom_kernel / (pass == 0 ? 1.f : aspect);
        std::array<float, 8> weights = {};
        for (const float curve : {radius, radius / 3.f})
        {
            std::array<float, 8> values;
            float total = 0.f;
            for (std::size_t tap = 0; tap != values.size(); ++tap)
            {
                const float distance = static_cast<float>(tap);
                values[tap] = std::exp(-distance * distance / (2.f * curve * curve));
                total += tap == 0 ? values[tap] : 2.f * values[tap];
            }
            for (std::size_t tap = 0; tap != values.size(); ++tap)
                weights[tap] += settings.bloom_scale * values[tap] / total;
        }
        std::copy_n(weights.begin(), 4, frame.bloom_weights[2 * pass].begin());
        std::copy_n(weights.begin() + 4, 4, frame.bloom_weights[2 * pass + 1].begin());
        float sum = 0.f;
        for (const float weight : weights)
            sum += weight;
        // Each pass rounds to 8 bits.
        const auto filtered = [sum](float value) {
            return std::floor(std::min(value * sum, 1.f) * 255.f + .5f) / 255.f;
        };
        white = filtered(white);
        white_alpha = filtered(white_alpha);
    }
    // Distorted areas show the color without its alpha.
    if (settings.fast_bloom || white == 0.f)
        frame.renderer_settings1[1] = 0;
    else
        frame.renderer_settings1[1] = white * white_alpha >= .5f / 255.f ? 2 : 1;
}

std::array<std::uint32_t, 2> r4_noise_tile(const R5ScreenEffects& effects,
    std::uint32_t texture_width, std::uint32_t texture_height) noexcept
{
    const auto size = [&effects](std::uint32_t texels) {
        const float pixels = static_cast<float>(texels) * effects.noise_scale + 1e-7f;
        return static_cast<std::uint32_t>(std::clamp(std::ceil(pixels), 1.f, 65536.f));
    };
    return {size(texture_width), size(texture_height)};
}

void store_r4_screen_effects(const R5ScreenEffects& effects,
    const std::array<std::uint32_t, 2>& resolution,
    const std::array<std::uint32_t, 2>& noise_tile,
    const std::array<std::uint32_t, 2>& noise_shift, R5GpuFrameData& frame) noexcept
{
    // The amounts travel in the alpha of vertex colors.
    const auto kept = [](float amount) {
        return std::clamp(std::floor((1.f - amount) * 255.f), 0.f, 255.f) / 255.f;
    };
    for (std::size_t channel = 0; channel != 3; ++channel)
    {
        frame.effect_color[channel] = 2.f * effects.color_base[channel];
        frame.effect_gray[channel] = effects.color_gray[channel];
        frame.effect_add[channel] = 2.f * effects.color_add[channel];
    }
    frame.effect_color[3] = kept(effects.noise);
    frame.effect_gray[3] = kept(effects.gray);
    frame.effect_add[3] =
        effects.color_map_influence > .001f ? effects.color_map_influence : 0.f;
    frame.effect_shift = {.5f * effects.duality[0], .5f * effects.duality[1],
        .5f * effects.blur, effects.color_map_interpolate};
    for (std::size_t axis = 0; axis != 2; ++axis)
    {
        frame.effect_noise[axis] = (static_cast<float>(noise_shift[axis]) + .5f) /
            static_cast<float>(noise_tile[axis]);
        frame.effect_noise[2 + axis] =
            static_cast<float>(resolution[axis] / noise_tile[axis] + 1U);
    }
}

std::array<float, 4> r4_unswizzled_vertex_color(
    float red, float green, float blue, float alpha) noexcept
{
    const auto quantize = [](float value) {
        return std::floor(std::clamp(value, 0.f, 1.f) * 255.f) / 255.f;
    };
    return {quantize(blue), quantize(green), quantize(red), quantize(alpha)};
}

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

bool store_r5_gameplay_inverse_matrix(const float* row_vector_matrix,
    std::array<float, 16>& shader_matrix) noexcept
{
    // Gauss-Jordan elimination with partial pivoting on [clip | identity],
    // where clip is the transposed (column-vector) matrix.
    std::array<std::array<double, 8>, 4> rows = {};
    for (std::size_t row = 0; row != 4; ++row)
    {
        for (std::size_t column = 0; column != 4; ++column)
            rows[row][column] = row_vector_matrix[column * 4 + row];
        rows[row][4 + row] = 1.0;
    }
    for (std::size_t pivot = 0; pivot != 4; ++pivot)
    {
        std::size_t best = pivot;
        for (std::size_t row = pivot + 1; row != 4; ++row)
        {
            if (std::abs(rows[row][pivot]) > std::abs(rows[best][pivot]))
                best = row;
        }
        const double divisor = rows[best][pivot];
        if (!std::isfinite(divisor) || divisor == 0.0)
            return false;
        std::swap(rows[pivot], rows[best]);
        for (double& value : rows[pivot])
            value /= divisor;
        for (std::size_t row = 0; row != 4; ++row)
        {
            if (row == pivot)
                continue;
            const double factor = rows[row][pivot];
            for (std::size_t column = 0; column != 8; ++column)
                rows[row][column] -= factor * rows[pivot][column];
        }
    }
    std::array<float, 16> result = {};
    for (std::size_t row = 0; row != 4; ++row)
    {
        const double depth = rows[row][6];
        result[row * 4 + 0] = static_cast<float>(rows[row][4]);
        result[row * 4 + 1] = static_cast<float>(rows[row][5]);
        // depth = 1 - (1 - depth), folded into the constant column.
        result[row * 4 + 2] = static_cast<float>(-depth);
        result[row * 4 + 3] = static_cast<float>(rows[row][7] + depth);
    }
    if (!finite_matrix(result))
        return false;
    shader_matrix = result;
    return true;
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

    const auto store_direction = [&](VertexSemantic semantic, std::uint32_t& packed) {
        const auto attribute = find_attribute(semantic);
        if (attribute == attributes.end())
            return;
        std::uint32_t direction = 0;
        if (attribute->format == VertexFormat::Rgba8Unorm)
        {
            std::uint32_t color = 0;
            std::memcpy(&color, source + attribute->offset, sizeof(color));
            direction = ((color >> 16U) & 0xffU) | (color & 0xff00U) |
                ((color & 0xffU) << 16U);
        }
        else if (attribute->format == VertexFormat::Float32x3)
        {
            std::array<float, 3> value = {};
            std::memcpy(value.data(), source + attribute->offset, sizeof(value));
            if (!std::ranges::all_of(value, [](float axis) { return std::isfinite(axis); }))
                return;
            direction = pack_snorm(value[0]) | (pack_snorm(value[1]) << 8U) |
                (pack_snorm(value[2]) << 16U);
        }
        else
            return;
        packed = (packed & 0xff000000U) | direction;
    };
    store_direction(VertexSemantic::Tangent, vertex.tangent_lod_factor);
    store_direction(VertexSemantic::Binormal, vertex.binormal_lod_opacity);

    const auto texcoord = find_attribute(VertexSemantic::TexCoord);
    if (texcoord != attributes.end())
    {
        if (texcoord->format == VertexFormat::Float32x2)
        {
            std::memcpy(vertex.uv0.data(), source + texcoord->offset,
                sizeof(vertex.uv0));
        }
        else if (texcoord->format == VertexFormat::Sint16x4)
        {
            std::array<std::int16_t, 4> packed = {};
            std::memcpy(packed.data(), source + texcoord->offset,
                sizeof(packed));
            constexpr float tree_quantization = 1.f / 2048.f;
            vertex.uv0 = {
                static_cast<float>(packed[0]) * tree_quantization,
                static_cast<float>(packed[1]) * tree_quantization,
            };
            vertex.vegetation_rigidity =
                static_cast<float>(packed[2]) * tree_quantization;
        }
        else if (texcoord->format == VertexFormat::Sint16x2)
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
    vertex.lod_uv1 = vertex.uv0;
    const auto lightmap_texcoord = find_attribute(VertexSemantic::TexCoord, 1);
    if (lightmap_texcoord != attributes.end())
    {
        if (lightmap_texcoord->format == VertexFormat::Float32x2)
        {
            std::memcpy(vertex.lod_uv1.data(),
                source + lightmap_texcoord->offset, sizeof(vertex.lod_uv1));
        }
        else if (lightmap_texcoord->format == VertexFormat::Sint16x2)
        {
            std::array<std::int16_t, 2> packed = {};
            std::memcpy(packed.data(), source + lightmap_texcoord->offset,
                sizeof(packed));
            constexpr float lightmap_quantization = 1.f / 32768.f;
            vertex.lod_uv1 = {
                static_cast<float>(packed[0]) * lightmap_quantization,
                static_cast<float>(packed[1]) * lightmap_quantization,
            };
        }
    }
    return std::ranges::all_of(vertex.position,
               [](float value) { return std::isfinite(value); }) &&
        std::ranges::all_of(vertex.uv0,
            [](float value) { return std::isfinite(value); }) &&
        std::ranges::all_of(vertex.lod_uv1,
            [](float value) { return std::isfinite(value); });
}

namespace
{
bool reserve_r5_gameplay_scene_snapshot(std::size_t input_count,
    R5GameplaySceneSnapshot& candidate, std::string& diagnostics)
{
    diagnostics.clear();
    if (input_count > std::numeric_limits<std::uint32_t>::max())
    {
        diagnostics = "Gameplay scene contains more than 32-bit draw indices";
        return false;
    }
    candidate.instances.reserve(input_count);
    candidate.boxes.reserve(input_count);
    candidate.draws.reserve(input_count);
    candidate.indirect_draws.reserve(input_count);
    candidate.dynamic_geometries.reserve(input_count);
    return true;
}

// Appends inputs[first, last). A rejected draw stops the append and may leave
// its instance and dynamic streams partially written.
bool append_r5_gameplay_draws(
    std::span<const R5GameplayDrawInput> inputs, std::size_t first,
    std::size_t last, R5GameplaySceneSnapshot& candidate,
    std::string& diagnostics)
{
    for (std::size_t index = first; index != last; ++index)
    {
        const R5GameplayDrawInput& input = inputs[index];
        const bool source_vertices = !input.dynamic_vertex_bytes.empty();
        const bool canonical_vertices = !input.dynamic_canonical_vertices.empty();
        const bool dynamic_geometry = source_vertices || canonical_vertices ||
            !input.dynamic_indices.empty();
        if ((!dynamic_geometry &&
                input.geometry_index == R5GameplayInvalidIndex) ||
            input.index_count == 0)
        {
            diagnostics = "Gameplay draw " + std::to_string(index) +
                " has no geometry or indices";
            return false;
        }
        if (!candidate.draws.empty() && r5_draw_stream(input.flags) <
                r5_draw_stream(candidate.draws.back().flags))
        {
            diagnostics = "Gameplay draw " + std::to_string(index) +
                " follows the draws of a later stream";
            return false;
        }
        if (dynamic_geometry &&
            (source_vertices == canonical_vertices ||
                input.dynamic_indices.empty() ||
                (source_vertices &&
                    (input.dynamic_vertex_layout.stride == 0 ||
                        input.dynamic_vertex_bytes.size() %
                            input.dynamic_vertex_layout.stride != 0)) ||
                input.first_index != 0 || input.vertex_offset != 0 ||
                input.index_count != input.dynamic_indices.size()))
        {
            diagnostics = "Gameplay draw " + std::to_string(index) +
                " has an incomplete dynamic geometry stream";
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
        instance.vegetation_color_scale = input.vegetation_color_scale;
        instance.vegetation_color_bias = input.vegetation_color_bias;
        instance.material_index = input.material_index;
        instance.skin_palette_offset = input.skin_palette_offset;
        instance.flags = input.flags;
        candidate.instances.push_back(instance);
        candidate.boxes.push_back(input.box);

        std::uint32_t geometry_index = input.geometry_index;
        std::uint32_t draw_flags = input.flags;
        std::uint32_t first_index = input.first_index;
        if (dynamic_geometry)
        {
            const std::size_t vertex_count = canonical_vertices ?
                input.dynamic_canonical_vertices.size() :
                input.dynamic_vertex_bytes.size() /
                    input.dynamic_vertex_layout.stride;
            constexpr std::size_t max_addressable_vertices =
                std::numeric_limits<std::uint32_t>::max() /
                sizeof(R5CanonicalVertex);
            constexpr std::size_t max_addressable_indices =
                std::numeric_limits<std::uint32_t>::max();
            if (vertex_count == 0 ||
                vertex_count > max_addressable_vertices -
                    candidate.dynamic_vertices.size() ||
                input.dynamic_indices.size() > max_addressable_indices -
                    candidate.dynamic_indices.size())
            {
                diagnostics = "Gameplay draw " + std::to_string(index) +
                    " exceeds the 32-bit dynamic geometry address space";
                return false;
            }
            if (vertex_count > R5GameplayMaxDynamicVertices)
            {
                diagnostics = "Gameplay draw " + std::to_string(index) +
                    " has more vertices than 16-bit indices can reach";
                return false;
            }
            const std::uint32_t vertex_base = static_cast<std::uint32_t>(
                candidate.dynamic_vertices.size() * sizeof(R5CanonicalVertex));
            first_index = static_cast<std::uint32_t>(candidate.dynamic_indices.size());
            if (canonical_vertices)
            {
                for (const R5CanonicalVertex& vertex :
                    input.dynamic_canonical_vertices)
                {
                    const bool finite =
                        std::ranges::all_of(vertex.position,
                            [](float value) { return std::isfinite(value); }) &&
                        std::ranges::all_of(vertex.uv0,
                            [](float value) { return std::isfinite(value); }) &&
                        std::ranges::all_of(vertex.lod_uv1,
                            [](float value) { return std::isfinite(value); }) &&
                        std::isfinite(vertex.vegetation_rigidity) &&
                        std::isfinite(vertex.lod_hemi);
                    if (!finite)
                    {
                        diagnostics = "Gameplay draw " + std::to_string(index) +
                            " has an invalid canonical dynamic vertex";
                        return false;
                    }
                    candidate.dynamic_vertices.push_back(vertex);
                }
            }
            else
            {
                for (std::size_t vertex_index = 0;
                    vertex_index != vertex_count; ++vertex_index)
                {
                    R5CanonicalVertex vertex;
                    if (!canonicalize_r5_gameplay_vertex(
                            input.dynamic_vertex_layout,
                            input.dynamic_vertex_bytes.data() +
                                vertex_index * input.dynamic_vertex_layout.stride,
                            vertex))
                    {
                        diagnostics = "Gameplay draw " + std::to_string(index) +
                            " has an invalid dynamic vertex";
                        return false;
                    }
                    candidate.dynamic_vertices.push_back(vertex);
                }
            }
            for (std::uint32_t dynamic_index : input.dynamic_indices)
            {
                if (dynamic_index >= vertex_count)
                {
                    diagnostics = "Gameplay draw " + std::to_string(index) +
                        " has an out-of-range dynamic index";
                    return false;
                }
                candidate.dynamic_indices.push_back(static_cast<std::uint16_t>(dynamic_index));
            }
            geometry_index = static_cast<std::uint32_t>(
                candidate.dynamic_geometries.size());
            candidate.dynamic_geometries.push_back({vertex_base,
                vertex_base + 12U, vertex_base + 16U, vertex_base + 24U, 0, 0,
                sizeof(R5CanonicalVertex), first_index,
                static_cast<std::uint32_t>(vertex_count),
                static_cast<std::uint32_t>(input.dynamic_indices.size()),
                0, 0});
            draw_flags |= R5GameplayDrawDynamicGeometry;
        }

        const std::uint32_t draw_index =
            static_cast<std::uint32_t>(candidate.draws.size());
        const std::uint32_t vertex_offset =
            std::bit_cast<std::uint32_t>(input.vertex_offset);
        candidate.draws.push_back({geometry_index, draw_index,
            input.material_index, first_index, input.index_count,
            vertex_offset, static_cast<std::uint32_t>(input.family),
            draw_flags});
        candidate.indirect_draws.push_back({input.index_count, 1,
            0, draw_index});
    }

    return true;
}
} // namespace

void sort_r5_grass_runs(std::span<R5GpuGrassRun> runs, std::span<const R5GpuGrassBlade> blades,
    const std::array<float, 4>& camera_position)
{
    std::ranges::stable_sort(runs, {}, [&](const R5GpuGrassRun& run) {
        const std::array<float, 3>& place = blades[run.first_blade].position;
        return std::hypot(place[0] - camera_position[0], place[1] - camera_position[1],
            place[2] - camera_position[2]);
    });
}

float r5_tree_sway(std::span<const std::byte> vertices, const float (&up)[3]) noexcept
{
    float sway = 0.f;
    for (; vertices.size() >= sizeof(VertexTree); vertices = vertices.subspan(sizeof(VertexTree)))
    {
        VertexTree vertex;
        std::memcpy(&vertex, vertices.data(), sizeof(vertex));
        const float height = vertex.position[0] * up[0] + vertex.position[1] * up[1] +
            vertex.position[2] * up[2];
        sway = std::max(sway, std::abs(height * static_cast<float>(vertex.texcoord[2]) / 2048.f));
    }
    return sway;
}

bool build_r5_gameplay_scene_snapshot(
    std::span<const R5GameplayDrawInput> inputs,
    R5GameplaySceneSnapshot& snapshot, std::string& diagnostics)
{
    R5GameplaySceneSnapshot candidate;
    if (!reserve_r5_gameplay_scene_snapshot(
            inputs.size(), candidate, diagnostics) ||
        !append_r5_gameplay_draws(
            inputs, 0, inputs.size(), candidate, diagnostics))
    {
        return false;
    }
    snapshot = std::move(candidate);
    return true;
}

bool rebuild_r5_gameplay_scene_snapshot(
    std::span<const R5GameplayDrawInput> inputs,
    R5GameplaySceneSnapshot& snapshot, std::string& diagnostics)
{
    snapshot.frame = {};
    snapshot.lights.clear();
    snapshot.local_shadows.clear();
    snapshot.instances.clear();
    snapshot.boxes.clear();
    snapshot.draws.clear();
    snapshot.dynamic_geometries.clear();
    snapshot.dynamic_vertices.clear();
    snapshot.dynamic_indices.clear();
    snapshot.water_boxes.clear();
    snapshot.skins.clear();
    snapshot.indirect_draws.clear();
    snapshot.omitted_draws = 0;
    if (!reserve_r5_gameplay_scene_snapshot(
            inputs.size(), snapshot, diagnostics))
    {
        return false;
    }
    std::string rejection;
    for (std::size_t index = 0; index != inputs.size(); ++index)
    {
        const std::size_t vertex_count = snapshot.dynamic_vertices.size();
        const std::size_t index_count = snapshot.dynamic_indices.size();
        if (append_r5_gameplay_draws(
                inputs, index, index + 1, snapshot, rejection))
        {
            continue;
        }
        snapshot.instances.resize(snapshot.draws.size());
        snapshot.boxes.resize(snapshot.draws.size());
        snapshot.dynamic_vertices.resize(vertex_count);
        snapshot.dynamic_indices.resize(index_count);
        if (snapshot.omitted_draws++ == 0)
            diagnostics = rejection;
    }
    return true;
}

namespace
{
// The rectangle of pixels that holds the points of a frame.
class ScreenArea
{
public:
    explicit ScreenArea(const R5GpuFrameData& frame) noexcept : frame_(frame) {}

    std::array<float, 4> screen() const noexcept
    {
        return {0.f, 0.f, frame_.resolution_and_inverse[0], frame_.resolution_and_inverse[1]};
    }

    void add(std::uint32_t domain, const std::array<float, 3>& place) noexcept
    {
        const auto& view = domain == 0 ? frame_.view_projection :
            domain == 1 ? frame_.hud_view_projection : frame_.camera_hud_view_projection;
        std::array<float, 4> clip;
        for (std::size_t row = 0; row != 4; ++row)
        {
            clip[row] = view[row * 4 + 3];
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                // See r5_draw_origin.
                clip[row] += view[row * 4 + axis] *
                    (place[axis] - (domain == 0 ? 0.f : frame_.camera_position[axis]));
            }
        }
        // An edge that crosses the plane of the camera has no bounds on the screen.
        if (!(clip[3] > .001f))
        {
            known_ = false;
            return;
        }
        for (std::size_t axis = 0; axis != 2; ++axis)
        {
            const float pixel =
                (clip[axis] / clip[3] * .5f + .5f) * frame_.resolution_and_inverse[axis];
            pixels_[axis] = std::min(pixels_[axis], pixel);
            pixels_[axis + 2] = std::max(pixels_[axis + 2], pixel);
        }
    }

    void add_box(std::uint32_t domain, const std::array<float, 3>& low,
        const std::array<float, 3>& high) noexcept
    {
        for (int corner = 0; corner != 8; ++corner)
        {
            add(domain, {(corner & 1) != 0 ? high[0] : low[0],
                (corner & 2) != 0 ? high[1] : low[1], (corner & 4) != 0 ? high[2] : low[2]});
        }
    }

    // All zero if nothing is on the screen.
    std::array<float, 4> pixels() const noexcept
    {
        if (!known_)
            return screen();
        std::array<float, 4> area;
        for (std::size_t axis = 0; axis != 2; ++axis)
        {
            // One pixel more, because the device rounds as well.
            const float size = frame_.resolution_and_inverse[axis];
            area[axis] = std::clamp(std::floor(pixels_[axis]) - 1.f, 0.f, size);
            area[axis + 2] = std::clamp(std::ceil(pixels_[axis + 2]) + 1.f, 0.f, size);
        }
        if (!(area[0] < area[2]) || !(area[1] < area[3]))
            return {};
        return area;
    }

private:
    static constexpr float Far = std::numeric_limits<float>::max();
    const R5GpuFrameData& frame_;
    std::array<float, 4> pixels_ = {Far, Far, -Far, -Far};
    bool known_ = true;
};

// The area and all pixels that lie up to "share" of the screen away.
std::array<float, 4> wider(
    std::array<float, 4> area, const R5GpuFrameData& frame, float share) noexcept
{
    for (std::size_t axis = 0; axis != 2; ++axis)
    {
        const float size = frame.resolution_and_inverse[axis];
        const float reach = std::ceil(size * share) + 1.f;
        area[axis] = std::max(area[axis] - reach, 0.f);
        area[axis + 2] = std::min(area[axis + 2] + reach, size);
    }
    return area;
}
} // namespace

std::array<float, 4> r5_distortion_area(const R5GameplaySceneSnapshot& scene) noexcept
{
    ScreenArea area(scene.frame);
    if (scene.frame.visor[0] > 0.f)
        return area.screen();
    const R5DrawRange range = r5_stream_draws(scene.draws, R5OrderedStream::Distortion);
    for (std::uint32_t index = range.first; index != range.end; ++index)
    {
        const R5SceneDraw& draw = scene.draws[index];
        const R5GpuInstanceRecord& instance = scene.instances[draw.instance_index];
        const std::uint32_t domain = draw.flags & R5GameplayDrawDomainMask;
        if ((draw.flags & R5GameplayDrawDynamicGeometry) != 0)
        {
            const R5GpuGeometryRecord& geometry = scene.dynamic_geometries[draw.geometry_index];
            const std::size_t first = geometry.position_offset_bytes / sizeof(R5CanonicalVertex);
            for (std::uint32_t vertex = 0; vertex != geometry.vertex_count; ++vertex)
            {
                const auto& local = scene.dynamic_vertices[first + vertex].position;
                const auto along = [&local](const std::array<float, 4>& row) {
                    return row[0] * local[0] + row[1] * local[1] + row[2] * local[2] + row[3];
                };
                area.add(domain, {along(instance.world_row0), along(instance.world_row1),
                    along(instance.world_row2)});
            }
            continue;
        }
        const std::array<float, 4>& sphere = instance.bounding_sphere;
        if (sphere[3] < 0.f)
            return area.screen();
        area.add_box(domain,
            {sphere[0] - sphere[3], sphere[1] - sphere[3], sphere[2] - sphere[3]},
            {sphere[0] + sphere[3], sphere[1] + sphere[3], sphere[2] + sphere[3]});
    }
    return area.pixels();
}

std::array<float, 4> r5_distortion_source(const R5GpuFrameData& frame) noexcept
{
    return wider(frame.distortion_area, frame, .05f * 128.f / 255.f);
}

std::array<float, 4> r5_water_source(const R5GameplaySceneSnapshot& scene) noexcept
{
    const R5DrawRange range = r5_stream_draws(scene.draws, R5OrderedStream::Water);
    if (range.first == range.end)
        return {};
    ScreenArea area(scene.frame);
    if (scene.water_boxes.empty())
        return area.screen();
    // vs_water moves the surface up and down.
    constexpr float Wave = 1.f / 60.f;
    for (const R5GpuDrawBox& box : scene.water_boxes)
    {
        const auto& [center, extent] = box;
        // Nobody knows where this water is.
        if (extent[0] < 0.f)
            return area.screen();
        const float height = extent[1] + Wave;
        area.add_box(0,
            {center[0] - extent[0], center[1] - height, center[2] - extent[2]},
            {center[0] + extent[0], center[1] + height, center[2] + extent[2]});
    }
    const std::array<float, 4> pixels = area.pixels();
    // See r5_water_background.
    return pixels[2] > 0.f ? wider(pixels, scene.frame, .5f * .5f * .5f * .05f) : pixels;
}

void clear_r5_gameplay_scene_content(R5GameplaySceneSnapshot& snapshot) noexcept
{
    snapshot.lights.clear();
    snapshot.local_shadows.clear();
    snapshot.instances.clear();
    snapshot.boxes.clear();
    snapshot.draws.clear();
    snapshot.grass_blades.clear();
    snapshot.grass_batches.clear();
    snapshot.dynamic_geometries.clear();
    snapshot.dynamic_vertices.clear();
    snapshot.dynamic_indices.clear();
    snapshot.water_boxes.clear();
    snapshot.skins.clear();
    snapshot.indirect_draws.clear();
    snapshot.omitted_draws = 0;
    snapshot.sun_shadow.settings[0] = 0;
    snapshot.frame.renderer_settings0[0] = 0;
    snapshot.frame.renderer_settings1[3] = 0;
    snapshot.frame.renderer_settings0[3] = 0;
    snapshot.frame.rain_simulation[1] = 0;
    snapshot.frame.rain_simulation[2] = R5GameplayInvalidIndex;
    snapshot.frame.rain_simulation[3] = 0;
}
} // namespace xray::render::r5
