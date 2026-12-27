#include "R5SurfaceContract.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace r5_surface_contract_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

bool close(float left, float right, float tolerance = 0.0001f)
{
    return std::abs(left - right) <= tolerance;
}

bool formats_match_the_r4_sdr_surface()
{
    constexpr R5SurfaceContract contract = r5_r4_surface_contract();
    return expect(contract.position_normal_material_format == VK_FORMAT_R16G16B16A16_SFLOAT,
                  "R4 position/normal/material must remain RGBA16F") &&
           expect(contract.albedo_gloss_format == VK_FORMAT_R8G8B8A8_UNORM,
                  "R4 SDR albedo/gloss must remain RGBA8 UNORM") &&
           expect(contract.depth_coverage_format == VK_FORMAT_D24_UNORM_S8_UINT,
                  "R4 depth/coverage must preserve D24S8") &&
           expect(contract.depth_clear == 1.0f && contract.stencil_clear == 0 &&
                      contract.geometry_stencil_reference == 0x01 &&
                      contract.geometry_stencil_compare_mask == 0xff &&
                      contract.geometry_stencil_write_mask == 0x7f,
                  "R4 geometry depth/stencil clear and coverage values changed");
}

bool normal_encoding_matches_gbuffer_stage()
{
    constexpr std::array<float, 3> normal = {0.6f, 0.0f, 0.8f};
    const std::array<float, 2> packed = r5_pack_surface_normal(normal);
    const std::array<float, 3> unpacked = r5_unpack_surface_normal(packed);
    return expect(close(packed[0], 0.0f) && close(packed[1], 0.8f),
                  "R4 azimuth/Z normal packing changed") &&
           expect(close(unpacked[0], normal[0]) && close(unpacked[1], normal[1]) &&
                      close(unpacked[2], normal[2]),
                  "R4 packed normal no longer round-trips");
}

bool hemi_material_encoding_matches_gbuffer_stage()
{
    const std::uint32_t empty = r5_pack_surface_hemi_material_bits(0.0f, 0.0f);
    const std::uint32_t full = r5_pack_surface_hemi_material_bits(1.0f, 1.333333333f);
    return expect(empty == 0x44000000u,
                  "R4 zero hemi/material payload bits changed") &&
           expect(full == 0xc3ffe000u,
                  "R4 full hemi/material payload bits changed") &&
           expect(close(r5_unpack_surface_hemi(empty), 0.0f) &&
                      close(r5_unpack_surface_material(empty), 0.0f),
                  "R4 zero hemi/material decode changed") &&
           expect(close(r5_unpack_surface_hemi(full), 255.0f / 254.8f) &&
                      close(r5_unpack_surface_material(full), 1.333333333f),
                  "R4 full hemi/material decode changed");
}

bool complete_surface_round_trips_channel_meaning()
{
    const R5PackedSurface packed =
        r5_pack_surface({0.0f, 1.0f, 0.0f}, 12.0f, 0.5f, 0.25f,
                        {0.2f, 0.4f, 0.8f}, 2.0f / 255.0f);
    const R5DecodedSurface decoded = r5_decode_surface(packed, {0.25f, -0.5f});
    return expect(close(decoded.view_position[0], 3.0f) &&
                      close(decoded.view_position[1], -6.0f) &&
                      close(decoded.view_position[2], 12.0f),
                  "view-space position reconstruction changed") &&
           expect(close(decoded.normal[0], 0.0f) && close(decoded.normal[1], 1.0f) &&
                      close(decoded.normal[2], 0.0f),
                  "surface normal channel changed") &&
           expect(close(decoded.albedo[0], 0.2f) && close(decoded.albedo[1], 0.4f) &&
                      close(decoded.albedo[2], 0.8f) &&
                      close(decoded.gloss, 2.0f / 255.0f),
                  "albedo/gloss channels changed") &&
           expect(decoded.hemi > 0.49f && decoded.hemi < 0.51f &&
                      decoded.material > 0.20f && decoded.material < 0.30f,
                  "hemi/material channels changed");
}
} // namespace r5_surface_contract_tests

int R5SurfaceContractTests(int, char**)
{
    using namespace r5_surface_contract_tests;

    if (!formats_match_the_r4_sdr_surface() || !normal_encoding_matches_gbuffer_stage() ||
        !hemi_material_encoding_matches_gbuffer_stage() ||
        !complete_surface_round_trips_channel_meaning())
    {
        return EXIT_FAILURE;
    }
    std::cout << "R5 surface contract tests passed\n";
    return EXIT_SUCCESS;
}
