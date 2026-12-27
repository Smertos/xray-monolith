#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace xray::render::r5
{
struct Matrix4x4
{
    // Column-major, matching GLSL mat4 and the R5 vertex push-constant contract.
    float elements[16] = {};
};

enum class VertexSemantic : std::uint8_t
{
    Position,
    BlendWeight,
    BlendIndices,
    Normal,
    TexCoord,
    Tangent,
    Binormal,
    Color,
};

enum class VertexFormat : std::uint8_t
{
    Float32,
    Float32x2,
    Float32x3,
    Float32x4,
    Uint8x4,
    Uint8x4Normalized,
    Rgba8Unorm,
    Sint16x2,
    Sint16x4,
    Sint16x2Normalized,
    Sint16x4Normalized,
    Uint16x2Normalized,
    Uint16x4Normalized,
    Float16x2,
    Float16x4,
};

constexpr std::uint32_t vertex_format_size(VertexFormat format) noexcept
{
    switch (format)
    {
    case VertexFormat::Float32: return 4;
    case VertexFormat::Float32x2: return 8;
    case VertexFormat::Float32x3: return 12;
    case VertexFormat::Float32x4: return 16;
    case VertexFormat::Uint8x4:
    case VertexFormat::Uint8x4Normalized:
    case VertexFormat::Rgba8Unorm: return 4;
    case VertexFormat::Sint16x2:
    case VertexFormat::Sint16x2Normalized:
    case VertexFormat::Uint16x2Normalized:
    case VertexFormat::Float16x2: return 4;
    case VertexFormat::Sint16x4:
    case VertexFormat::Sint16x4Normalized:
    case VertexFormat::Uint16x4Normalized:
    case VertexFormat::Float16x4: return 8;
    }
    return 0;
}

constexpr std::uint32_t vertex_format_alignment(VertexFormat format) noexcept
{
    switch (format)
    {
    case VertexFormat::Uint8x4:
    case VertexFormat::Uint8x4Normalized:
    case VertexFormat::Rgba8Unorm: return 1;
    case VertexFormat::Sint16x2:
    case VertexFormat::Sint16x4:
    case VertexFormat::Sint16x2Normalized:
    case VertexFormat::Sint16x4Normalized:
    case VertexFormat::Uint16x2Normalized:
    case VertexFormat::Uint16x4Normalized:
    case VertexFormat::Float16x2:
    case VertexFormat::Float16x4: return 2;
    case VertexFormat::Float32:
    case VertexFormat::Float32x2:
    case VertexFormat::Float32x3:
    case VertexFormat::Float32x4: return 4;
    }
    return 0;
}

inline bool finite_vertex_attribute(VertexFormat format, const std::byte* source) noexcept
{
    std::size_t component_count = 0;
    switch (format)
    {
    case VertexFormat::Float32: component_count = 1; break;
    case VertexFormat::Float32x2: component_count = 2; break;
    case VertexFormat::Float32x3: component_count = 3; break;
    case VertexFormat::Float32x4: component_count = 4; break;
    case VertexFormat::Float16x2: component_count = 2; break;
    case VertexFormat::Float16x4: component_count = 4; break;
    default: return true;
    }

    if (format == VertexFormat::Float16x2 || format == VertexFormat::Float16x4)
    {
        for (std::size_t component = 0; component < component_count; ++component)
        {
            std::uint16_t bits = 0;
            std::memcpy(&bits, source + component * sizeof(bits), sizeof(bits));
            if ((bits & 0x7c00u) == 0x7c00u)
                return false;
        }
        return true;
    }

    for (std::size_t component = 0; component < component_count; ++component)
    {
        float value = 0.f;
        std::memcpy(&value, source + component * sizeof(value), sizeof(value));
        if (!std::isfinite(value))
            return false;
    }
    return true;
}

struct VertexAttribute
{
    static constexpr std::uint8_t MaxSemanticIndex = 15;

    VertexSemantic semantic = VertexSemantic::Position;
    std::uint8_t semantic_index = 0;
    VertexFormat format = VertexFormat::Float32x3;
    std::uint32_t offset = 0;
};

struct VertexLayout
{
    static constexpr std::size_t MaxAttributes = 16;

    std::uint32_t stride = 0;
    const VertexAttribute* attributes = nullptr;
    std::size_t attribute_count = 0;
};

enum class IndexFormat : std::uint8_t
{
    Uint16,
    Uint32,
};

constexpr std::uint32_t index_format_size(IndexFormat format) noexcept
{
    switch (format)
    {
    case IndexFormat::Uint16: return 2;
    case IndexFormat::Uint32: return 4;
    }
    return 0;
}

struct ByteView
{
    const std::byte* data = nullptr;
    std::size_t size = 0;
};

struct StaticMeshData
{
    VertexLayout vertex_layout;
    ByteView vertex_bytes;
    std::size_t vertex_count = 0;
    IndexFormat index_format = IndexFormat::Uint32;
    ByteView index_bytes;
    std::size_t index_count = 0;
};

struct GeometrySlice
{
    std::uint32_t first_vertex = 0;
    std::uint32_t vertex_count = 0;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
};

struct GeometryBounds
{
    float sphere_center[3] = {};
    float sphere_radius = 0.f;
    float box_min[3] = {};
    float box_max[3] = {};
};

enum class MainColorFormat : std::uint8_t
{
    Bgra8Unorm,
    Bgra8Srgb,
    Rgba16Float,
};

enum class MainDepthFormat : std::uint8_t
{
    D32Float,
    D24UnormS8Uint,
    D16Unorm,
};

enum class SampleCount : std::uint8_t
{
    One = 1,
};

struct MainPassCompatibility
{
    MainColorFormat color_format = MainColorFormat::Bgra8Unorm;
    MainDepthFormat depth_format = MainDepthFormat::D32Float;
    SampleCount samples = SampleCount::One;
};

struct VertexPositionColor
{
    float position[3] = {};
    std::uint32_t color = 0xffffffffu;
};

struct VertexPositionTexcoord
{
    float position[3] = {};
    float texcoord[2] = {};
};

struct VertexTL
{
    float position[4] = {};
    std::uint32_t color = 0xffffffffu;
    float texcoord[2] = {};
};

// Native level.geom layout consumed by the R4 deffer_base_lmh_* vertex family.
// Attribute order is the reflected SPIR-V location order, not byte-offset order.
struct VertexDeferredStaticLmh
{
    float position[3] = {};
    std::uint32_t normal = 0;
    std::uint32_t tangent = 0;
    std::uint32_t binormal = 0;
    std::int16_t texcoord[2] = {};
    std::int16_t lightmap_hemi[2] = {};
};

// CPU-skinned R4 v_model input used by the deferred model shader family.
struct VertexDeferredModel
{
    float position[4] = {};
    float normal[3] = {};
    float tangent[3] = {};
    float binormal[3] = {};
    float texcoord[2] = {};
};

// Native level.geom layout consumed by the R4 deffer_tree_* vertex family.
struct VertexTree
{
    float position[3] = {};
    std::uint32_t normal_hemi = 0;
    std::uint32_t tangent = 0;
    std::uint32_t binormal = 0;
    std::int16_t texcoord[4] = {};
};

// Native dynamic layout consumed by the archived R4 lod vertex shader.
struct VertexLod
{
    float position0[3] = {};
    float position1[3] = {};
    float normal0[3] = {};
    float normal1[3] = {};
    std::uint32_t sun_alpha_factor = 0;
    float texcoord0[2] = {};
    float texcoord1[2] = {};
    std::uint32_t rgb_hemi0 = 0;
    std::uint32_t rgb_hemi1 = 0;
};

// Reflected set=0, binding=0 ABI for the R4 dynamic_transforms block.
struct DeferredStaticTransformBlock
{
    float world_view_projection[16] = {};
    float world_view[12] = {};
    float world[12] = {};
    float material[4] = {};
    float hemi_cube_positive_faces[4] = {};
    float hemi_cube_negative_faces[4] = {};
    float detail_parameters[4] = {};
};

// Reflected set=0, binding=2 ABI for the R4 static_globals block.
struct R4StaticGlobalsBlock
{
    float view[12] = {};
    float inverse_view[12] = {};
    float projection[16] = {};
    float view_projection[16] = {};
    float tail[17][4] = {};
};

// Reflected set=0, binding=42 ABI for deffer_tree_*'s $Globals block.
struct TreeConstantsBlock
{
    float hdr10_parameters[10][4] = {};
    float transform[12] = {};
    float view_transform[12] = {};
    float constants[4] = {};
    float color_scale[4] = {};
    float color_bias[4] = {};
    float wind[4] = {};
    float wave[4] = {};
    float sun[4] = {};
};

// Reflected set=0, binding=41 ABI for the R4 point/reflected light programs.
struct DynamicLightBlock
{
    float color[4] = {};
    float position[4] = {};
    float direction[4] = {};
};

// Reflected set=0, binding=42 ABI for accum_volume's $Globals block.
struct LightVolumeGlobalsBlock
{
    float hdr10_parameters[10][4] = {};
    float texgen[16] = {};
};

// Reflected set=0, binding=43 ABI for accum_spot's $Globals block.
struct SpotLightGlobalsBlock
{
    float hdr10_parameters[10][4] = {};
    float sunmask[12] = {};
    float shadow[16] = {};
    float lightmap[2][4] = {};
};

// Reflected set=0, binding=43 ABI for accum_sun_near's $Globals block.
struct SunLightGlobalsBlock
{
    float hdr10_parameters[10][4] = {};
    float sunmask[12] = {};
    float shadow[16] = {};
};

// Reflected $Globals ABI for accum_emissive_det. The R4 PDA parameters follow
// the shared HDR constant prefix even when the SDR path leaves that prefix at
// its neutral zero value.
struct EmissiveGlobalsBlock
{
    float hdr10_parameters[10][4] = {};
    float pda_params[4] = {};
};

// Reflected set=0, binding=42 ABI for combine_1_nomsaa's $Globals block.
struct CombineGlobalsBlock
{
    float hdr10_parameters[10][4] = {};
    float environment_color[4] = {};
    float hemisphere_parameters[4] = {};
    float ssao_noise_tile_factor = 0.f;
    float ssao_kernel_size = 0.f;
    float padding[2] = {};
};

// Reflected set=0, binding=42 ABI for combine_2_NAA's $Globals block.
struct PostCombineGlobalsBlock
{
    float hdr10_parameters[10][4] = {};
    float edge_barrier[4] = {};
    float edge_weights[4] = {};
    float edge_kernel[4] = {};
    float vignette_control[4] = {};
    float tonemap_a = 0.f;
    float tonemap_b = 0.f;
    float tonemap_c = 0.f;
    float tonemap_d = 0.f;
    float tonemap_e = 0.f;
    float tonemap_f = 0.f;
    float tonemap_w = 0.f;
    float tonemap_exposure = 0.f;
    float tonemap_gamma = 0.f;
    float tonemap_enabled = 0.f;
};

struct DeferredStaticResourceBinding
{
    static constexpr std::uint32_t DescriptorSet = 0;
    static constexpr std::uint32_t DynamicTransforms = 0;
    static constexpr std::uint32_t StaticGlobals = 2;
    static constexpr std::uint32_t BaseSampler = 6;
    static constexpr std::uint32_t BaseTexture = 7;
    static constexpr std::uint32_t BumpTexture = 9;
    static constexpr std::uint32_t BumpErrorTexture = 10;
    static constexpr std::uint32_t LightmapTexture = 14;
    static constexpr std::uint32_t TerrainMaskTexture = 15;
    static constexpr std::uint32_t TerrainDetailTextureFirst = 16;
    static constexpr std::uint32_t TerrainNormalTextureFirst = 20;
    static constexpr std::uint32_t TreeConstants = 42;
    static constexpr std::uint32_t GBufferAttachmentCount = 2;
};

enum class R4MaterialRecipe : std::uint8_t
{
    Opaque,
    AlphaTest,
    Terrain,
    TreeWind,
    TreeStatic,
    TreeWindBlend,
    TreeStaticBlend,
    Emissive,
    Lod,
};

// Per-texture and per-shader inputs of R4's diffuse lighting.
struct R4SurfaceLighting
{
    // Material of the base texture's .thm; 1 is R4's default.
    float thm_material = 1.f;
    // Value a selflight shader writes over the light accumulator. Negative
    // selects the PDA display factor of the frame.
    float emissive_light = 0.f;
};

static_assert(sizeof(Matrix4x4) == 64, "R5 matrices must remain 64-byte push constants");
static_assert(sizeof(VertexPositionColor) == 16, "R5 position-color vertices must remain 16 bytes");
static_assert(sizeof(VertexPositionTexcoord) == 20, "R5 position-UV vertices must remain 20 bytes");
static_assert(sizeof(VertexTL) == 28, "R5 transformed-lit vertices must remain 28 bytes");
static_assert(sizeof(VertexDeferredStaticLmh) == 32,
    "R5 lightmapped deferred-static vertices must match the packed level.geom ABI");
static_assert(sizeof(VertexDeferredModel) == 60,
    "R5 deferred model vertices must match the archived R4 v_model ABI");
static_assert(sizeof(VertexLod) == 76,
    "R5 LOD impostor vertices must match the archived R4 shader ABI");
static_assert(sizeof(VertexTree) == 32,
    "R5 tree vertices must match the packed level.geom ABI");
static_assert(sizeof(DeferredStaticTransformBlock) == 224,
    "R5 deferred-static transforms must match the reflected R4 constant-buffer ABI");
static_assert(sizeof(R4StaticGlobalsBlock) == 496,
    "R5 static globals must match the reflected R4 constant-buffer ABI");
static_assert(sizeof(TreeConstantsBlock) == 352,
    "R5 tree constants must match the reflected R4 $Globals ABI");
static_assert(sizeof(DynamicLightBlock) == 48,
    "R5 dynamic-light constants must match the reflected R4 ABI");
static_assert(sizeof(LightVolumeGlobalsBlock) == 224,
    "R5 light-volume globals must match accum_volume's reflected ABI");
static_assert(sizeof(SpotLightGlobalsBlock) == 304,
    "R5 spot-light globals must match accum_spot's reflected ABI");
static_assert(sizeof(SunLightGlobalsBlock) == 272,
    "R5 sun-light globals must match accum_sun_near's reflected ABI");
static_assert(sizeof(CombineGlobalsBlock) == 208,
    "R5 combine globals must match combine_1_nomsaa's reflected ABI");
static_assert(sizeof(PostCombineGlobalsBlock) == 264,
    "R5 post-combine globals must match combine_2_NAA's reflected ABI");

inline VertexLayout vertex_position_color_layout() noexcept
{
    static constexpr VertexAttribute attributes[] = {
        { VertexSemantic::Position, 0, VertexFormat::Float32x3, 0 },
        { VertexSemantic::Color, 0, VertexFormat::Rgba8Unorm, 12 },
    };
    return { sizeof(VertexPositionColor), attributes, 2 };
}

inline VertexLayout vertex_position_texcoord_layout() noexcept
{
    static constexpr VertexAttribute attributes[] = {
        { VertexSemantic::Position, 0, VertexFormat::Float32x3, 0 },
        { VertexSemantic::TexCoord, 0, VertexFormat::Float32x2, 12 },
    };
    return { sizeof(VertexPositionTexcoord), attributes, 2 };
}

inline VertexLayout vertex_deferred_static_lmh_layout() noexcept
{
    static constexpr VertexAttribute attributes[] = {
        { VertexSemantic::Normal, 0, VertexFormat::Rgba8Unorm, 12 },
        { VertexSemantic::Tangent, 0, VertexFormat::Rgba8Unorm, 16 },
        { VertexSemantic::Binormal, 0, VertexFormat::Rgba8Unorm, 20 },
        { VertexSemantic::TexCoord, 0, VertexFormat::Sint16x2, 24 },
        { VertexSemantic::TexCoord, 1, VertexFormat::Sint16x2, 28 },
        { VertexSemantic::Position, 0, VertexFormat::Float32x3, 0 },
    };
    return { sizeof(VertexDeferredStaticLmh), attributes, 6 };
}

inline VertexLayout vertex_deferred_static_layout() noexcept
{
    static constexpr VertexAttribute attributes[] = {
        { VertexSemantic::Normal, 0, VertexFormat::Rgba8Unorm, 12 },
        { VertexSemantic::Tangent, 0, VertexFormat::Rgba8Unorm, 16 },
        { VertexSemantic::Binormal, 0, VertexFormat::Rgba8Unorm, 20 },
        { VertexSemantic::TexCoord, 0, VertexFormat::Sint16x2, 24 },
        { VertexSemantic::Position, 0, VertexFormat::Float32x3, 0 },
    };
    return { sizeof(VertexDeferredStaticLmh), attributes, 5 };
}

inline VertexLayout vertex_deferred_model_layout() noexcept
{
    static constexpr VertexAttribute attributes[] = {
        { VertexSemantic::Position, 0, VertexFormat::Float32x4, 0 },
        { VertexSemantic::Normal, 0, VertexFormat::Float32x3, 16 },
        { VertexSemantic::Tangent, 0, VertexFormat::Float32x3, 28 },
        { VertexSemantic::Binormal, 0, VertexFormat::Float32x3, 40 },
        { VertexSemantic::TexCoord, 0, VertexFormat::Float32x2, 52 },
    };
    return { sizeof(VertexDeferredModel), attributes, 5 };
}

inline VertexLayout vertex_tree_layout() noexcept
{
    static constexpr VertexAttribute attributes[] = {
        { VertexSemantic::Position, 0, VertexFormat::Float32x3, 0 },
        { VertexSemantic::Normal, 0, VertexFormat::Rgba8Unorm, 12 },
        { VertexSemantic::Tangent, 0, VertexFormat::Rgba8Unorm, 16 },
        { VertexSemantic::Binormal, 0, VertexFormat::Rgba8Unorm, 20 },
        { VertexSemantic::TexCoord, 0, VertexFormat::Sint16x4, 24 },
    };
    return { sizeof(VertexTree), attributes, 5 };
}

inline VertexLayout vertex_lod_layout() noexcept
{
    // The archived shader optimizes NORMAL0/1 out, but retaining locations 2
    // and 3 keeps the following R4 semantic locations exact.
    static constexpr VertexAttribute attributes[] = {
        { VertexSemantic::Position, 0, VertexFormat::Float32x3, 0 },
        { VertexSemantic::Position, 1, VertexFormat::Float32x3, 12 },
        { VertexSemantic::Normal, 0, VertexFormat::Float32x3, 24 },
        { VertexSemantic::Normal, 1, VertexFormat::Float32x3, 36 },
        { VertexSemantic::TexCoord, 0, VertexFormat::Float32x2, 52 },
        { VertexSemantic::TexCoord, 1, VertexFormat::Float32x2, 60 },
        { VertexSemantic::TexCoord, 2, VertexFormat::Rgba8Unorm, 68 },
        { VertexSemantic::TexCoord, 3, VertexFormat::Rgba8Unorm, 72 },
        { VertexSemantic::Color, 0, VertexFormat::Rgba8Unorm, 48 },
    };
    return { sizeof(VertexLod), attributes, 9 };
}

inline void r4_pack_matrix_3x4(
    const float* engine_rows, float (&destination)[12]) noexcept
{
    // X-Ray transforms row vectors and keeps translation in row 3. DXC lowers
    // R4's mul(float3x4, position) to OpVectorTimesMatrix, so each SPIR-V
    // matrix column must contain one engine column.
    for (std::size_t row = 0; row != 3; ++row)
    {
        for (std::size_t column = 0; column != 4; ++column)
            destination[row * 4 + column] =
                engine_rows[column * 4 + row];
    }
}

inline float r4_progressive_lod(float ssa, float start, float end) noexcept
{
    if (!std::isfinite(ssa) || !std::isfinite(start) ||
        !std::isfinite(end) || start <= end)
        return 0.0f;
    return std::sqrt(std::clamp(
        (ssa - end) / (start - end), 0.0f, 1.0f));
}

inline std::size_t r4_slide_window_index(
    float lod, std::size_t count) noexcept
{
    if (count <= 1)
        return 0;
    const float clamped = std::clamp(lod, 0.0f, 1.0f);
    const float selected =
        (1.0f - clamped) * static_cast<float>(count - 1) + 0.5f;
    return std::min(static_cast<std::size_t>(selected), count - 1);
}

template <typename Vertex, typename Index>
inline StaticMeshData make_typed_static_mesh_data(const Vertex* vertices, std::size_t vertex_count,
    const Index* indices, std::size_t index_count, const VertexLayout& layout) noexcept
{
    static_assert(std::is_same<Index, std::uint16_t>::value || std::is_same<Index, std::uint32_t>::value,
        "R5 bootstrap static meshes require uint16_t or uint32_t indices");
    const std::size_t vertex_size = vertex_count <= std::numeric_limits<std::size_t>::max() /
            sizeof(Vertex) ? vertex_count * sizeof(Vertex) : 0;
    const std::size_t index_size = index_count <= std::numeric_limits<std::size_t>::max() /
            sizeof(Index) ? index_count * sizeof(Index) : 0;
    constexpr IndexFormat index_format = std::is_same<Index, std::uint16_t>::value ?
        IndexFormat::Uint16 : IndexFormat::Uint32;
    return { layout, { reinterpret_cast<const std::byte*>(vertices), vertex_size }, vertex_count, index_format,
        { reinterpret_cast<const std::byte*>(indices), index_size }, index_count };
}

template <typename Index>
inline StaticMeshData make_static_mesh_data(const VertexPositionColor* vertices, std::size_t vertex_count,
    const Index* indices, std::size_t index_count) noexcept
{
    return make_typed_static_mesh_data(vertices, vertex_count, indices, index_count,
        vertex_position_color_layout());
}

template <typename Index>
inline StaticMeshData make_static_mesh_data(const VertexPositionTexcoord* vertices, std::size_t vertex_count,
    const Index* indices, std::size_t index_count) noexcept
{
    return make_typed_static_mesh_data(vertices, vertex_count, indices, index_count,
        vertex_position_texcoord_layout());
}

template <typename Index>
inline StaticMeshData make_static_mesh_data(const VertexDeferredStaticLmh* vertices, std::size_t vertex_count,
    const Index* indices, std::size_t index_count) noexcept
{
    return make_typed_static_mesh_data(vertices, vertex_count, indices, index_count,
        vertex_deferred_static_lmh_layout());
}

struct MeshHandle
{
    static constexpr std::uint32_t InvalidSlot = std::numeric_limits<std::uint32_t>::max();

    std::uint64_t owner = 0;
    std::uint32_t slot = InvalidSlot;
    std::uint32_t generation = 0;
};

struct TextureHandle
{
    static constexpr std::uint32_t InvalidSlot = std::numeric_limits<std::uint32_t>::max();

    std::uint64_t owner = 0;
    std::uint32_t slot = InvalidSlot;
    std::uint32_t generation = 0;
};

struct CombineDraw
{
    R4StaticGlobalsBlock static_globals;
    CombineGlobalsBlock globals;
    PostCombineGlobalsBlock post_globals;
    TextureHandle environment[2];
    float frame_delta = 0.f;
    float tonemap_middle_gray = 1.f;
    float tonemap_adaptation = 1.f;
    float tonemap_low_luminance = 0.4f;
    float tonemap_amount = 0.7f;
};

constexpr std::size_t R4MaterialTextureCount = 9;

// Places in R4MaterialTextures for every recipe but Terrain, which has its own.
enum class R4SurfaceTexture : std::size_t
{
    Bump,
    // The "#" texture: what compression took from the normal.
    BumpError,
    Detail,
    DetailBump,
    DetailBumpError,
    // The baked light of a lightmapped forward surface, s_lmap.
    Light,
};

// Textures beside the base and the lightmap. Terrain needs all of them; other
// recipes may leave any handle invalid.
struct R4MaterialTextures
{
    std::array<TextureHandle, R4MaterialTextureCount> handles = {};
    float detail_scale = 1.0f;
    // The alpha of BumpError holds the height of the surface.
    bool steep_parallax = false;
};

struct WorldPipelineHandle
{
    static constexpr std::uint32_t InvalidSlot = std::numeric_limits<std::uint32_t>::max();

    std::uint64_t owner = 0;
    std::uint32_t slot = InvalidSlot;
    std::uint32_t generation = 0;
};

enum class WorldDrawKind : std::uint8_t
{
    PositionColor,
    SampledOpaque,
};

enum class WorldTopology : std::uint8_t
{
    TriangleList,
};

struct SampledOpaqueMaterialHandle
{
    static constexpr std::uint32_t InvalidSlot = std::numeric_limits<std::uint32_t>::max();

    std::uint64_t owner = 0;
    std::uint32_t slot = InvalidSlot;
    std::uint32_t generation = 0;
};

struct DeferredStaticLmhDraw
{
    MeshHandle mesh;
    SampledOpaqueMaterialHandle material;
    GeometrySlice slice;
    DeferredStaticTransformBlock transforms;
};

struct DeferredDynamicDraw
{
    const VertexDeferredModel* vertices = nullptr;
    std::size_t vertex_count = 0;
    const std::uint32_t* indices = nullptr;
    std::size_t index_count = 0;
    SampledOpaqueMaterialHandle material;
    DeferredStaticTransformBlock transforms;
};

struct TreeDraw
{
    MeshHandle mesh;
    SampledOpaqueMaterialHandle material;
    GeometrySlice slice;
    DeferredStaticTransformBlock transforms;
    R4StaticGlobalsBlock static_globals;
    TreeConstantsBlock constants;
};

struct LodDraw
{
    std::array<VertexLod, 4> vertices;
    SampledOpaqueMaterialHandle material;
    R4StaticGlobalsBlock static_globals;
};

struct PointLightDraw
{
    MeshHandle sphere;
    GeometrySlice slice;
    DeferredStaticTransformBlock transforms;
    R4StaticGlobalsBlock static_globals;
    LightVolumeGlobalsBlock volume_globals;
    DynamicLightBlock light;
    bool reflected = false;
};

struct SpotLightDraw
{
    MeshHandle cone;
    GeometrySlice slice;
    DeferredStaticTransformBlock transforms;
    R4StaticGlobalsBlock static_globals;
    LightVolumeGlobalsBlock volume_globals;
    SpotLightGlobalsBlock spot_globals;
    DynamicLightBlock light;
    std::uint32_t shadow_page =
        std::numeric_limits<std::uint32_t>::max();
};

struct ShadowModelDraw
{
    const VertexDeferredModel* vertices = nullptr;
    std::size_t vertex_count = 0;
    const std::uint32_t* indices = nullptr;
    std::size_t index_count = 0;
    SampledOpaqueMaterialHandle material;
    DeferredStaticTransformBlock transforms;
};

struct ShadowStaticDraw
{
    MeshHandle mesh;
    SampledOpaqueMaterialHandle material;
    GeometrySlice slice;
    DeferredStaticTransformBlock transforms;
};

struct ShadowTreeDraw
{
    MeshHandle mesh;
    SampledOpaqueMaterialHandle material;
    GeometrySlice slice;
    DeferredStaticTransformBlock transforms;
    TreeConstantsBlock constants;
};

struct SpotShadowLightDraw
{
    std::uint32_t page = 0;
    std::uint32_t tile_x = 0;
    std::uint32_t tile_y = 0;
    std::uint32_t tile_size = 0;
    R4StaticGlobalsBlock static_globals;
    std::size_t model_caster_first = 0;
    std::size_t model_caster_count = 0;
    std::size_t static_caster_first = 0;
    std::size_t static_caster_count = 0;
    std::size_t tree_caster_first = 0;
    std::size_t tree_caster_count = 0;
};

struct SpotShadowPass
{
    const ShadowModelDraw* model_casters = nullptr;
    std::size_t model_caster_count = 0;
    const ShadowStaticDraw* static_casters = nullptr;
    std::size_t static_caster_count = 0;
    const ShadowTreeDraw* tree_casters = nullptr;
    std::size_t tree_caster_count = 0;
    const SpotShadowLightDraw* lights = nullptr;
    std::size_t light_count = 0;
    std::uint32_t page_count = 0;
};

struct SunLightDraw
{
    DeferredStaticTransformBlock transforms;
    R4StaticGlobalsBlock static_globals;
    LightVolumeGlobalsBlock vertex_globals;
    SunLightGlobalsBlock sun_globals;
    DynamicLightBlock light;
};

struct UiPipelineHandle
{
    static constexpr std::uint32_t InvalidSlot = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t slot = InvalidSlot;
    std::uint32_t generation = 0;
};

struct WorldPipelineCompatibility
{
    WorldPipelineHandle handle;
    // The attribute view is immutable and remains valid while handle remains live.
    VertexLayout vertex_layout;
    MainPassCompatibility main_pass;
    WorldDrawKind draw_kind = WorldDrawKind::PositionColor;
    WorldTopology topology = WorldTopology::TriangleList;
};

constexpr bool operator==(MeshHandle left, MeshHandle right) noexcept
{
    return left.owner == right.owner && left.slot == right.slot && left.generation == right.generation;
}

constexpr bool operator!=(MeshHandle left, MeshHandle right) noexcept { return !(left == right); }
constexpr bool operator==(TextureHandle left, TextureHandle right) noexcept
{
    return left.owner == right.owner && left.slot == right.slot && left.generation == right.generation;
}
constexpr bool operator!=(TextureHandle left, TextureHandle right) noexcept { return !(left == right); }
constexpr bool operator==(WorldPipelineHandle left, WorldPipelineHandle right) noexcept
{
    return left.owner == right.owner && left.slot == right.slot && left.generation == right.generation;
}
constexpr bool operator!=(WorldPipelineHandle left, WorldPipelineHandle right) noexcept { return !(left == right); }
constexpr bool operator==(SampledOpaqueMaterialHandle left, SampledOpaqueMaterialHandle right) noexcept
{
    return left.owner == right.owner && left.slot == right.slot && left.generation == right.generation;
}
constexpr bool operator!=(SampledOpaqueMaterialHandle left, SampledOpaqueMaterialHandle right) noexcept
{
    return !(left == right);
}
constexpr bool operator==(UiPipelineHandle left, UiPipelineHandle right) noexcept
{
    return left.slot == right.slot && left.generation == right.generation;
}
constexpr bool operator!=(UiPipelineHandle left, UiPipelineHandle right) noexcept { return !(left == right); }

constexpr bool valid_handle_value(MeshHandle handle) noexcept
{
    return handle.owner != 0 && handle.slot != MeshHandle::InvalidSlot && handle.generation != 0;
}

constexpr bool valid_handle_value(TextureHandle handle) noexcept
{
    return handle.owner != 0 && handle.slot != TextureHandle::InvalidSlot && handle.generation != 0;
}

constexpr bool valid_handle_value(WorldPipelineHandle handle) noexcept
{
    return handle.owner != 0 && handle.slot != WorldPipelineHandle::InvalidSlot && handle.generation != 0;
}

constexpr bool valid_handle_value(SampledOpaqueMaterialHandle handle) noexcept
{
    return handle.owner != 0 && handle.slot != SampledOpaqueMaterialHandle::InvalidSlot && handle.generation != 0;
}

constexpr bool valid_handle_value(UiPipelineHandle handle) noexcept
{
    return handle.slot != UiPipelineHandle::InvalidSlot && handle.generation != 0;
}

enum class RenderDomain : std::uint8_t
{
    World,
    Hud,
    CameraAttachedHud,
};

enum class R4EmissiveRecipe : std::uint8_t
{
    Constant,
    Pda,
    Luma,
};

struct EmissiveDraw
{
    const VertexDeferredModel* vertices = nullptr;
    std::size_t vertex_count = 0;
    const std::uint32_t* indices = nullptr;
    std::size_t index_count = 0;
    DeferredStaticTransformBlock transforms;
    float pda_params[4] = {};
    R4EmissiveRecipe recipe = R4EmissiveRecipe::Constant;
    RenderDomain domain = RenderDomain::World;
};

struct IndexedDraw
{
    MeshHandle mesh;
    Matrix4x4 mvp;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::int32_t vertex_offset = 0;
    WorldPipelineHandle pipeline;
    WorldDrawKind draw_kind = WorldDrawKind::PositionColor;
    WorldTopology topology = WorldTopology::TriangleList;
    SampledOpaqueMaterialHandle material;
    RenderDomain domain = RenderDomain::World;
};

// Frame-owned typed geometry. The backend copies both arrays into its mapped
// per-frame upload storage before recording the indexed draw.
struct DynamicIndexedDraw
{
    VertexLayout vertex_layout;
    ByteView vertex_bytes;
    std::size_t vertex_count = 0;
    const std::uint32_t* indices = nullptr;
    std::size_t index_count = 0;
    Matrix4x4 mvp;
    WorldPipelineHandle pipeline;
    WorldDrawKind draw_kind = WorldDrawKind::PositionColor;
    WorldTopology topology = WorldTopology::TriangleList;
    SampledOpaqueMaterialHandle material;
    RenderDomain domain = RenderDomain::World;
};

inline DynamicIndexedDraw make_dynamic_indexed_draw(const VertexPositionColor* vertices,
    std::size_t vertex_count, const std::uint32_t* indices, std::size_t index_count,
    const Matrix4x4& mvp, WorldPipelineHandle pipeline, RenderDomain domain = RenderDomain::World) noexcept
{
    const std::size_t byte_size = vertex_count <= std::numeric_limits<std::size_t>::max() /
            sizeof(VertexPositionColor) ? vertex_count * sizeof(VertexPositionColor) : 0;
    return { vertex_position_color_layout(),
        { reinterpret_cast<const std::byte*>(vertices), byte_size }, vertex_count,
        indices, index_count, mvp, pipeline, WorldDrawKind::PositionColor,
        WorldTopology::TriangleList, {}, domain };
}

inline DynamicIndexedDraw make_dynamic_indexed_draw(const VertexPositionTexcoord* vertices,
    std::size_t vertex_count, const std::uint32_t* indices, std::size_t index_count,
    const Matrix4x4& mvp, WorldPipelineHandle pipeline, SampledOpaqueMaterialHandle material,
    RenderDomain domain = RenderDomain::World) noexcept
{
    const std::size_t byte_size = vertex_count <= std::numeric_limits<std::size_t>::max() /
            sizeof(VertexPositionTexcoord) ? vertex_count * sizeof(VertexPositionTexcoord) : 0;
    return { vertex_position_texcoord_layout(),
        { reinterpret_cast<const std::byte*>(vertices), byte_size }, vertex_count,
        indices, index_count, mvp, pipeline, WorldDrawKind::SampledOpaque,
        WorldTopology::TriangleList, material, domain };
}

enum class WorldSubmissionFlags : std::uint32_t
{
    None = 0,
    DeferredStaticLmh = 1u << 0,
    Tree = 1u << 1,
    DeferredDynamic = 1u << 2,
};

// Backend-neutral snapshot copied into the frame queue; callers retain no
// mutable alias and no engine object pointer crosses this boundary.
struct WorldSubmission
{
    MeshHandle mesh;
    WorldPipelineHandle pipeline;
    Matrix4x4 model;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::int32_t vertex_offset = 0;
    WorldSubmissionFlags flags = WorldSubmissionFlags::None;
    WorldDrawKind draw_kind = WorldDrawKind::PositionColor;
    WorldTopology topology = WorldTopology::TriangleList;
    SampledOpaqueMaterialHandle material;
    MeshHandle deferred_mesh;
    GeometrySlice deferred_slice;
    RenderDomain domain = RenderDomain::World;
};

enum class TextureFormat : std::uint8_t
{
    Rgba8Unorm,
    Rgba8Srgb,
    Bgra8Unorm,
    Bgra8Srgb,
    A8Unorm,
    Bc1Unorm,
    Bc1Srgb,
    Bc2Unorm,
    Bc2Srgb,
    Bc3Unorm,
    Bc3Srgb,
    Bc4Unorm,
    Bc5Unorm,
};

constexpr bool texture_format_srgb(TextureFormat format) noexcept
{
    return format == TextureFormat::Rgba8Srgb || format == TextureFormat::Bgra8Srgb ||
        format == TextureFormat::Bc1Srgb || format == TextureFormat::Bc2Srgb ||
        format == TextureFormat::Bc3Srgb;
}

constexpr bool texture_format_compressed(TextureFormat format) noexcept
{
    return format >= TextureFormat::Bc1Unorm;
}

constexpr std::uint32_t texture_format_block_bytes(TextureFormat format) noexcept
{
    if (!texture_format_compressed(format))
        return format == TextureFormat::A8Unorm ? 1u : 4u;
    return format == TextureFormat::Bc1Unorm || format == TextureFormat::Bc1Srgb ||
            format == TextureFormat::Bc4Unorm ?
        8u : 16u;
}

struct TextureSubresource
{
    std::uint32_t mip_level = 0;
    std::uint32_t array_layer = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t data_offset = 0;
    std::size_t data_size = 0;
};

struct TextureImageDescription
{
    TextureFormat format = TextureFormat::Rgba8Unorm;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mip_levels = 0;
    std::uint32_t array_layers = 0;
    bool cube = false;
    const std::byte* data = nullptr;
    std::size_t data_size = 0;
    const TextureSubresource* subresources = nullptr;
    std::size_t subresource_count = 0;
};

struct SampledImageInfo
{
    TextureFormat format = TextureFormat::Rgba8Unorm;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mip_levels = 0;
    std::uint32_t array_layers = 0;
    bool cube = false;
    bool srgb = false;
};

enum class UiTopology : std::uint8_t
{
    TriangleList,
    TriangleStrip,
    LineList,
    LineStrip,
};

struct UiScissor
{
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct UiDraw
{
    UiPipelineHandle pipeline;
    TextureHandle texture;
    UiTopology topology = UiTopology::TriangleList;
    UiScissor scissor;
    const VertexTL* vertices = nullptr;
    std::size_t vertex_count = 0;
    const std::uint32_t* indices = nullptr;
    std::size_t index_count = 0;
};

enum class DrawPacketValidation : std::uint8_t
{
    Valid,
    NullVertices,
    NullIndices,
    NullImageData,
    NullSubresources,
    NullAttributes,
    EmptyVertices,
    EmptyIndices,
    EmptyImage,
    EmptyDraw,
    EmptyScissor,
    EmptyVertexLayout,
    InvalidVertexSemantic,
    InvalidVertexFormat,
    InvalidIndexFormat,
    InvalidVertexStride,
    InvalidVertexAttribute,
    DuplicateVertexAttribute,
    OverlappingVertexAttributes,
    MissingPosition,
    InvalidPositionFormat,
    VertexByteSizeOverflow,
    IndexByteSizeOverflow,
    ImageByteSizeOverflow,
    VertexByteSizeMismatch,
    IndexByteSizeMismatch,
    VertexCountOverflow,
    IndexCountOverflow,
    NonFiniteVertex,
    IndexOutOfRange,
    InvalidGeometrySlice,
    GeometryRangeOverflow,
    GeometryOutOfRange,
    InvalidGeometryBounds,
    InvalidMainPassCompatibility,
    IncompatibleVertexLayout,
    IncompatibleMainPass,
    InvalidMeshHandle,
    InvalidTextureHandle,
    InvalidWorldPipelineHandle,
    InvalidMaterialHandle,
    InvalidUiPipelineHandle,
    InvalidWorldSubmissionFlags,
    InvalidWorldDrawKind,
    InvalidRenderDomain,
    MissingSampledMaterial,
    UnexpectedSampledMaterial,
    InvalidTopology,
    InvalidImageDimensions,
    InvalidImageLayout,
    InvalidSubresource,
    DrawRangeOverflow,
    DrawOutOfRange,
    VertexOffsetOutOfRange,
    NonFiniteMatrix,
};

constexpr bool valid(DrawPacketValidation result) noexcept { return result == DrawPacketValidation::Valid; }
inline DrawPacketValidation validate_vertex_layout(const VertexLayout& layout) noexcept;

constexpr bool operator==(VertexAttribute left, VertexAttribute right) noexcept
{
    return left.semantic == right.semantic && left.semantic_index == right.semantic_index &&
        left.format == right.format && left.offset == right.offset;
}

constexpr bool operator!=(VertexAttribute left, VertexAttribute right) noexcept { return !(left == right); }
constexpr bool operator==(GeometrySlice left, GeometrySlice right) noexcept
{
    return left.first_vertex == right.first_vertex && left.vertex_count == right.vertex_count &&
        left.first_index == right.first_index && left.index_count == right.index_count;
}
constexpr bool operator!=(GeometrySlice left, GeometrySlice right) noexcept { return !(left == right); }

inline bool operator==(const GeometryBounds& left, const GeometryBounds& right) noexcept
{
    if (left.sphere_radius != right.sphere_radius)
        return false;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        if (left.sphere_center[axis] != right.sphere_center[axis] || left.box_min[axis] != right.box_min[axis] ||
            left.box_max[axis] != right.box_max[axis])
            return false;
    }
    return true;
}
inline bool operator!=(const GeometryBounds& left, const GeometryBounds& right) noexcept { return !(left == right); }

inline bool complete_layout_equal(const VertexLayout& left, const VertexLayout& right) noexcept
{
    if (!valid(validate_vertex_layout(left)) || !valid(validate_vertex_layout(right)) ||
        left.stride != right.stride || left.attribute_count != right.attribute_count)
    {
        return false;
    }
    for (std::size_t index = 0; index < left.attribute_count; ++index)
    {
        if (left.attributes[index] != right.attributes[index])
            return false;
    }
    return true;
}

constexpr bool operator==(MainPassCompatibility left, MainPassCompatibility right) noexcept
{
    return left.color_format == right.color_format && left.depth_format == right.depth_format &&
        left.samples == right.samples;
}

constexpr bool operator!=(MainPassCompatibility left, MainPassCompatibility right) noexcept
{
    return !(left == right);
}

inline DrawPacketValidation validate_vertex_layout(const VertexLayout& layout) noexcept
{
    if (!layout.attributes && layout.attribute_count != 0)
        return DrawPacketValidation::NullAttributes;
    if (layout.attribute_count == 0)
        return DrawPacketValidation::EmptyVertexLayout;
    if (layout.stride == 0)
        return DrawPacketValidation::InvalidVertexStride;
    if (layout.attribute_count > VertexLayout::MaxAttributes)
        return DrawPacketValidation::InvalidVertexAttribute;

    bool has_position = false;
    for (std::size_t index = 0; index < layout.attribute_count; ++index)
    {
        const VertexAttribute& attribute = layout.attributes[index];
        if (static_cast<std::uint8_t>(attribute.semantic) > static_cast<std::uint8_t>(VertexSemantic::Color))
            return DrawPacketValidation::InvalidVertexSemantic;
        if (attribute.semantic_index > VertexAttribute::MaxSemanticIndex)
            return DrawPacketValidation::InvalidVertexAttribute;
        const std::uint32_t size = vertex_format_size(attribute.format);
        const std::uint32_t alignment = vertex_format_alignment(attribute.format);
        if (size == 0 || alignment == 0)
            return DrawPacketValidation::InvalidVertexFormat;
        if (attribute.offset % alignment != 0 || layout.stride % alignment != 0)
            return DrawPacketValidation::InvalidVertexAttribute;
        if (attribute.offset > layout.stride || size > layout.stride - attribute.offset)
            return DrawPacketValidation::InvalidVertexAttribute;
        if (attribute.semantic == VertexSemantic::Position && attribute.semantic_index == 0)
        {
            if (attribute.format != VertexFormat::Float32x3 && attribute.format != VertexFormat::Float32x4)
                return DrawPacketValidation::InvalidPositionFormat;
            has_position = true;
        }

        const std::uint32_t end = attribute.offset + size;
        for (std::size_t previous = 0; previous < index; ++previous)
        {
            const VertexAttribute& other = layout.attributes[previous];
            if (attribute.semantic == other.semantic && attribute.semantic_index == other.semantic_index)
                return DrawPacketValidation::DuplicateVertexAttribute;
            const std::uint32_t other_size = vertex_format_size(other.format);
            const std::uint32_t other_end = other.offset + other_size;
            if (attribute.offset < other_end && other.offset < end)
                return DrawPacketValidation::OverlappingVertexAttributes;
        }
    }
    return has_position ? DrawPacketValidation::Valid : DrawPacketValidation::MissingPosition;
}

inline DrawPacketValidation validate_geometry_bounds(const GeometryBounds& bounds) noexcept
{
    if (!std::isfinite(bounds.sphere_radius) || bounds.sphere_radius < 0.f)
        return DrawPacketValidation::InvalidGeometryBounds;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(bounds.sphere_center[axis]) || !std::isfinite(bounds.box_min[axis]) ||
            !std::isfinite(bounds.box_max[axis]) || bounds.box_min[axis] > bounds.box_max[axis])
        {
            return DrawPacketValidation::InvalidGeometryBounds;
        }
    }
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_main_pass_compatibility(MainPassCompatibility compatibility) noexcept
{
    if (static_cast<std::uint8_t>(compatibility.color_format) >
            static_cast<std::uint8_t>(MainColorFormat::Rgba16Float) ||
        static_cast<std::uint8_t>(compatibility.depth_format) >
            static_cast<std::uint8_t>(MainDepthFormat::D16Unorm) ||
        compatibility.samples != SampleCount::One)
    {
        return DrawPacketValidation::InvalidMainPassCompatibility;
    }
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_world_pipeline_compatibility(
    const WorldPipelineCompatibility& pipeline) noexcept
{
    if (!valid_handle_value(pipeline.handle))
        return DrawPacketValidation::InvalidWorldPipelineHandle;
    if (static_cast<std::uint8_t>(pipeline.draw_kind) > static_cast<std::uint8_t>(WorldDrawKind::SampledOpaque))
        return DrawPacketValidation::InvalidWorldDrawKind;
    if (pipeline.topology != WorldTopology::TriangleList)
        return DrawPacketValidation::InvalidTopology;
    const DrawPacketValidation layout = validate_vertex_layout(pipeline.vertex_layout);
    if (!valid(layout))
        return layout;
    return validate_main_pass_compatibility(pipeline.main_pass);
}

inline DrawPacketValidation validate_pipeline_for_mesh(const WorldPipelineCompatibility& pipeline,
    const VertexLayout& mesh_layout, MainPassCompatibility main_pass) noexcept
{
    const DrawPacketValidation declaration = validate_world_pipeline_compatibility(pipeline);
    if (!valid(declaration))
        return declaration;
    const VertexLayout exact_layout = pipeline.draw_kind == WorldDrawKind::PositionColor ?
        vertex_position_color_layout() : vertex_position_texcoord_layout();
    if (!complete_layout_equal(pipeline.vertex_layout, exact_layout))
        return DrawPacketValidation::IncompatibleVertexLayout;
    if (!complete_layout_equal(pipeline.vertex_layout, mesh_layout))
        return DrawPacketValidation::IncompatibleVertexLayout;
    if (pipeline.main_pass != main_pass)
        return DrawPacketValidation::IncompatibleMainPass;
    return DrawPacketValidation::Valid;
}

inline std::uint32_t index_value(const StaticMeshData& mesh, std::size_t index) noexcept
{
    const std::size_t offset = index * index_format_size(mesh.index_format);
    if (mesh.index_format == IndexFormat::Uint16)
    {
        std::uint16_t value = 0;
        std::memcpy(&value, mesh.index_bytes.data + offset, sizeof(value));
        return value;
    }
    std::uint32_t value = 0;
    std::memcpy(&value, mesh.index_bytes.data + offset, sizeof(value));
    return value;
}

inline DrawPacketValidation validate_geometry_slice(const GeometrySlice& slice,
    std::uint32_t mesh_vertex_count, std::uint32_t mesh_index_count,
    IndexFormat index_format, const std::byte* index_bytes) noexcept
{
    if (slice.vertex_count == 0 || slice.index_count == 0)
        return DrawPacketValidation::InvalidGeometrySlice;
    if (slice.first_vertex > std::numeric_limits<std::uint32_t>::max() - slice.vertex_count ||
        slice.first_index > std::numeric_limits<std::uint32_t>::max() - slice.index_count)
    {
        return DrawPacketValidation::GeometryRangeOverflow;
    }
    if (slice.first_vertex + slice.vertex_count > mesh_vertex_count ||
        slice.first_index + slice.index_count > mesh_index_count)
    {
        return DrawPacketValidation::GeometryOutOfRange;
    }
    if (slice.first_vertex > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
        return DrawPacketValidation::VertexOffsetOutOfRange;
    if (!index_bytes)
        return DrawPacketValidation::NullIndices;
    const std::uint32_t index_size = index_format_size(index_format);
    if (index_size == 0)
        return DrawPacketValidation::InvalidIndexFormat;
    const std::uint32_t end = slice.first_index + slice.index_count;
    for (std::uint32_t index = slice.first_index; index < end; ++index)
    {
        std::uint32_t value = 0;
        if (index_format == IndexFormat::Uint16)
        {
            std::uint16_t narrow = 0;
            std::memcpy(&narrow, index_bytes + static_cast<std::size_t>(index) * index_size, sizeof(narrow));
            value = narrow;
        }
        else
        {
            std::memcpy(&value, index_bytes + static_cast<std::size_t>(index) * index_size, sizeof(value));
        }
        if (value >= slice.vertex_count)
            return DrawPacketValidation::IndexOutOfRange;
    }
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_static_mesh(const StaticMeshData& mesh) noexcept
{
    const DrawPacketValidation layout = validate_vertex_layout(mesh.vertex_layout);
    if (!valid(layout))
        return layout;
    if (!mesh.vertex_bytes.data && mesh.vertex_count != 0)
        return DrawPacketValidation::NullVertices;
    if (!mesh.index_bytes.data && mesh.index_count != 0)
        return DrawPacketValidation::NullIndices;
    if (mesh.vertex_count == 0)
        return DrawPacketValidation::EmptyVertices;
    if (mesh.index_count == 0)
        return DrawPacketValidation::EmptyIndices;
    if (mesh.vertex_count > std::numeric_limits<std::uint32_t>::max())
        return DrawPacketValidation::VertexCountOverflow;
    if (mesh.index_count > std::numeric_limits<std::uint32_t>::max())
        return DrawPacketValidation::IndexCountOverflow;
    if (mesh.vertex_count > std::numeric_limits<std::size_t>::max() / mesh.vertex_layout.stride)
        return DrawPacketValidation::VertexByteSizeOverflow;
    const std::size_t expected_vertex_bytes = mesh.vertex_count * mesh.vertex_layout.stride;
    if (mesh.vertex_bytes.size != expected_vertex_bytes)
        return DrawPacketValidation::VertexByteSizeMismatch;
    const std::uint32_t index_size = index_format_size(mesh.index_format);
    if (index_size == 0)
        return DrawPacketValidation::InvalidIndexFormat;
    if (mesh.index_count > std::numeric_limits<std::size_t>::max() / index_size)
        return DrawPacketValidation::IndexByteSizeOverflow;
    const std::size_t expected_index_bytes = mesh.index_count * index_size;
    if (mesh.index_bytes.size != expected_index_bytes)
        return DrawPacketValidation::IndexByteSizeMismatch;

    for (std::size_t vertex = 0; vertex < mesh.vertex_count; ++vertex)
    {
        const std::byte* vertex_source = mesh.vertex_bytes.data + vertex * mesh.vertex_layout.stride;
        for (std::size_t index = 0; index < mesh.vertex_layout.attribute_count; ++index)
        {
            const VertexAttribute& attribute = mesh.vertex_layout.attributes[index];
            if (!finite_vertex_attribute(attribute.format, vertex_source + attribute.offset))
                return DrawPacketValidation::NonFiniteVertex;
        }
    }
    for (std::size_t index = 0; index < mesh.index_count; ++index)
    {
        if (index_value(mesh, index) >= mesh.vertex_count)
            return DrawPacketValidation::IndexOutOfRange;
    }
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_geometry_slice(const StaticMeshData& mesh,
    const GeometrySlice& slice) noexcept
{
    const DrawPacketValidation mesh_validation = validate_static_mesh(mesh);
    if (!valid(mesh_validation))
        return mesh_validation;
    return validate_geometry_slice(slice, static_cast<std::uint32_t>(mesh.vertex_count),
        static_cast<std::uint32_t>(mesh.index_count), mesh.index_format, mesh.index_bytes.data);
}

inline DrawPacketValidation validate_world_material_contract(WorldDrawKind draw_kind,
    WorldTopology topology, SampledOpaqueMaterialHandle material) noexcept
{
    if (static_cast<std::uint8_t>(draw_kind) > static_cast<std::uint8_t>(WorldDrawKind::SampledOpaque))
        return DrawPacketValidation::InvalidWorldDrawKind;
    if (topology != WorldTopology::TriangleList)
        return DrawPacketValidation::InvalidTopology;
    if (draw_kind == WorldDrawKind::SampledOpaque)
        return valid_handle_value(material) ? DrawPacketValidation::Valid : DrawPacketValidation::MissingSampledMaterial;
    return valid_handle_value(material) ? DrawPacketValidation::UnexpectedSampledMaterial : DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_indexed_draw(const IndexedDraw& draw,
    std::uint32_t mesh_vertex_count, std::uint32_t mesh_index_count,
    const std::uint32_t* mesh_indices = nullptr) noexcept
{
    if (!valid_handle_value(draw.mesh))
        return DrawPacketValidation::InvalidMeshHandle;
    if (!valid_handle_value(draw.pipeline))
        return DrawPacketValidation::InvalidWorldPipelineHandle;
    const DrawPacketValidation material = validate_world_material_contract(draw.draw_kind, draw.topology, draw.material);
    if (!valid(material))
        return material;
    if (static_cast<std::uint8_t>(draw.domain) >
        static_cast<std::uint8_t>(RenderDomain::CameraAttachedHud))
    {
        return DrawPacketValidation::InvalidRenderDomain;
    }
    if (draw.index_count == 0)
        return DrawPacketValidation::EmptyDraw;
    if (draw.first_index > std::numeric_limits<std::uint32_t>::max() - draw.index_count)
        return DrawPacketValidation::DrawRangeOverflow;
    if (draw.first_index + draw.index_count > mesh_index_count)
        return DrawPacketValidation::DrawOutOfRange;

    if (mesh_indices)
    {
        const std::uint32_t end_index = draw.first_index + draw.index_count;
        for (std::uint32_t index = draw.first_index; index < end_index; ++index)
        {
            const std::int64_t vertex = static_cast<std::int64_t>(mesh_indices[index]) + draw.vertex_offset;
            if (vertex < 0 || vertex >= mesh_vertex_count)
                return DrawPacketValidation::VertexOffsetOutOfRange;
        }
    }

    for (float element : draw.mvp.elements)
    {
        if (!std::isfinite(element))
            return DrawPacketValidation::NonFiniteMatrix;
    }
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_dynamic_indexed_draw(const DynamicIndexedDraw& draw) noexcept
{
    if (!valid_handle_value(draw.pipeline))
        return DrawPacketValidation::InvalidWorldPipelineHandle;
    const DrawPacketValidation material =
        validate_world_material_contract(draw.draw_kind, draw.topology, draw.material);
    if (!valid(material))
        return material;
    if (static_cast<std::uint8_t>(draw.domain) >
        static_cast<std::uint8_t>(RenderDomain::CameraAttachedHud))
    {
        return DrawPacketValidation::InvalidRenderDomain;
    }
    const VertexLayout expected_layout = draw.draw_kind == WorldDrawKind::PositionColor ?
        vertex_position_color_layout() : vertex_position_texcoord_layout();
    if (!complete_layout_equal(draw.vertex_layout, expected_layout))
        return DrawPacketValidation::IncompatibleVertexLayout;
    if (!draw.vertex_bytes.data && draw.vertex_count != 0)
        return DrawPacketValidation::NullVertices;
    if (!draw.indices && draw.index_count != 0)
        return DrawPacketValidation::NullIndices;
    if (draw.vertex_count == 0)
        return DrawPacketValidation::EmptyVertices;
    if (draw.index_count == 0)
        return DrawPacketValidation::EmptyDraw;
    if (draw.vertex_count > std::numeric_limits<std::uint32_t>::max())
        return DrawPacketValidation::VertexCountOverflow;
    if (draw.index_count > std::numeric_limits<std::uint32_t>::max())
        return DrawPacketValidation::IndexCountOverflow;
    if (draw.vertex_count > std::numeric_limits<std::size_t>::max() / draw.vertex_layout.stride)
        return DrawPacketValidation::VertexByteSizeOverflow;
    const std::size_t expected_vertex_bytes = draw.vertex_count * draw.vertex_layout.stride;
    if (draw.vertex_bytes.size != expected_vertex_bytes)
        return DrawPacketValidation::VertexByteSizeMismatch;
    if (draw.index_count > std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t))
        return DrawPacketValidation::IndexByteSizeOverflow;
    for (std::size_t vertex = 0; vertex < draw.vertex_count; ++vertex)
    {
        const std::byte* source = draw.vertex_bytes.data + vertex * draw.vertex_layout.stride;
        for (std::size_t attribute = 0; attribute < draw.vertex_layout.attribute_count; ++attribute)
        {
            const VertexAttribute& declaration = draw.vertex_layout.attributes[attribute];
            if (!finite_vertex_attribute(declaration.format, source + declaration.offset))
                return DrawPacketValidation::NonFiniteVertex;
        }
    }
    for (std::size_t index = 0; index < draw.index_count; ++index)
    {
        if (draw.indices[index] >= draw.vertex_count)
            return DrawPacketValidation::IndexOutOfRange;
    }
    for (float element : draw.mvp.elements)
    {
        if (!std::isfinite(element))
            return DrawPacketValidation::NonFiniteMatrix;
    }
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_world_submission(const WorldSubmission& submission) noexcept
{
    if (!valid_handle_value(submission.mesh))
        return DrawPacketValidation::InvalidMeshHandle;
    if (!valid_handle_value(submission.pipeline))
        return DrawPacketValidation::InvalidWorldPipelineHandle;
    const DrawPacketValidation material =
        validate_world_material_contract(submission.draw_kind, submission.topology, submission.material);
    if (!valid(material))
        return material;
    if (submission.flags != WorldSubmissionFlags::None)
        return DrawPacketValidation::InvalidWorldSubmissionFlags;
    if (static_cast<std::uint8_t>(submission.domain) >
        static_cast<std::uint8_t>(RenderDomain::CameraAttachedHud))
    {
        return DrawPacketValidation::InvalidRenderDomain;
    }
    if (submission.index_count == 0)
        return DrawPacketValidation::EmptyDraw;
    if (submission.first_index > std::numeric_limits<std::uint32_t>::max() - submission.index_count)
        return DrawPacketValidation::DrawRangeOverflow;
    for (float element : submission.model.elements)
    {
        if (!std::isfinite(element))
            return DrawPacketValidation::NonFiniteMatrix;
    }
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_texture_image(const TextureImageDescription& image) noexcept
{
    if (image.width == 0 || image.height == 0 || image.mip_levels == 0 || image.array_layers == 0)
        return DrawPacketValidation::InvalidImageDimensions;
    if (image.cube && (image.array_layers % 6u) != 0)
        return DrawPacketValidation::InvalidImageDimensions;
    if (!image.data && image.data_size != 0)
        return DrawPacketValidation::NullImageData;
    if (image.data_size == 0)
        return DrawPacketValidation::EmptyImage;
    if (!image.subresources && image.subresource_count != 0)
        return DrawPacketValidation::NullSubresources;
    if (image.array_layers > std::numeric_limits<std::size_t>::max() / image.mip_levels)
        return DrawPacketValidation::ImageByteSizeOverflow;
    if (image.subresource_count != static_cast<std::size_t>(image.mip_levels) * image.array_layers)
        return DrawPacketValidation::InvalidImageLayout;

    std::size_t expected_offset = 0;
    for (std::size_t index = 0; index < image.subresource_count; ++index)
    {
        const TextureSubresource& subresource = image.subresources[index];
        const std::uint32_t expected_mip = static_cast<std::uint32_t>(index % image.mip_levels);
        const std::uint32_t expected_layer = static_cast<std::uint32_t>(index / image.mip_levels);
        const std::uint32_t expected_width = std::max(1u, image.width >> expected_mip);
        const std::uint32_t expected_height = std::max(1u, image.height >> expected_mip);
        const std::uint64_t blocks_x = texture_format_compressed(image.format) ?
            (static_cast<std::uint64_t>(expected_width) + 3u) / 4u : expected_width;
        const std::uint64_t blocks_y = texture_format_compressed(image.format) ?
            (static_cast<std::uint64_t>(expected_height) + 3u) / 4u : expected_height;
        const std::uint64_t expected_size = blocks_x * blocks_y * texture_format_block_bytes(image.format);
        if (expected_size > std::numeric_limits<std::size_t>::max() ||
            subresource.mip_level != expected_mip || subresource.array_layer != expected_layer ||
            subresource.width != expected_width || subresource.height != expected_height ||
            subresource.data_offset != expected_offset || subresource.data_size != expected_size ||
            subresource.data_offset > image.data_size ||
            subresource.data_size > image.data_size - subresource.data_offset)
        {
            return DrawPacketValidation::InvalidSubresource;
        }
        expected_offset += subresource.data_size;
    }
    if (expected_offset != image.data_size)
        return DrawPacketValidation::InvalidImageLayout;
    return DrawPacketValidation::Valid;
}

inline DrawPacketValidation validate_ui_draw(const UiDraw& draw) noexcept
{
    if (!valid_handle_value(draw.pipeline))
        return DrawPacketValidation::InvalidUiPipelineHandle;
    if (!valid_handle_value(draw.texture))
        return DrawPacketValidation::InvalidTextureHandle;
    if (static_cast<std::uint8_t>(draw.topology) > static_cast<std::uint8_t>(UiTopology::LineStrip))
        return DrawPacketValidation::InvalidTopology;
    if (!draw.vertices && draw.vertex_count != 0)
        return DrawPacketValidation::NullVertices;
    if (!draw.indices && draw.index_count != 0)
        return DrawPacketValidation::NullIndices;
    if (draw.vertex_count == 0)
        return DrawPacketValidation::EmptyVertices;
    if (draw.index_count == 0)
        return DrawPacketValidation::EmptyDraw;
    if (draw.scissor.width == 0 || draw.scissor.height == 0)
        return DrawPacketValidation::EmptyScissor;
    if (draw.vertex_count > std::numeric_limits<std::size_t>::max() / sizeof(VertexTL))
        return DrawPacketValidation::VertexByteSizeOverflow;
    if (draw.index_count > std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t))
        return DrawPacketValidation::IndexByteSizeOverflow;
    if (draw.vertex_count > std::numeric_limits<std::uint32_t>::max())
        return DrawPacketValidation::VertexCountOverflow;
    if (draw.index_count > std::numeric_limits<std::uint32_t>::max())
        return DrawPacketValidation::IndexCountOverflow;

    for (std::size_t vertex = 0; vertex < draw.vertex_count; ++vertex)
    {
        for (float coordinate : draw.vertices[vertex].position)
        {
            if (!std::isfinite(coordinate))
                return DrawPacketValidation::NonFiniteVertex;
        }
        for (float coordinate : draw.vertices[vertex].texcoord)
        {
            if (!std::isfinite(coordinate))
                return DrawPacketValidation::NonFiniteVertex;
        }
    }
    for (std::size_t index = 0; index < draw.index_count; ++index)
    {
        if (draw.indices[index] >= draw.vertex_count)
            return DrawPacketValidation::IndexOutOfRange;
    }
    return DrawPacketValidation::Valid;
}
} // namespace xray::render::r5
