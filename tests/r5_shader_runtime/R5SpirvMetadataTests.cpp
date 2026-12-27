#include "R5ProgramLayout.h"
#include "R5SpirvMetadata.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace r5_spirv_metadata_tests
{
using xray::render::r5::R5SpirvMetadata;
using xray::render::r5::reflect_r5_spirv;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

bool rejects_malformed_modules()
{
    R5SpirvMetadata metadata;
    std::string diagnostics;
    if (!expect(!reflect_r5_spirv({}, metadata, diagnostics),
                "empty SPIR-V modules must be rejected") ||
        !expect(diagnostics == "SPIR-V module is shorter than its header",
                "short-module diagnostics must be exact"))
    {
        return false;
    }

    const std::vector<std::uint32_t> invalid_magic = {
        0u, 0x00010600u, 0u, 1u, 0u,
    };
    if (!expect(!reflect_r5_spirv(invalid_magic, metadata, diagnostics),
                "invalid SPIR-V magic must be rejected") ||
        !expect(diagnostics == "SPIR-V module has an invalid magic number",
                "invalid-magic diagnostics must be exact"))
    {
        return false;
    }

    const std::vector<std::uint32_t> zero_word_count = {
        0x07230203u, 0x00010600u, 0u, 1u, 0u, 0u,
    };
    return expect(!reflect_r5_spirv(zero_word_count, metadata, diagnostics),
                  "zero-length SPIR-V instructions must be rejected") &&
           expect(diagnostics == "SPIR-V instruction at word 5 has zero word count",
                  "invalid-instruction diagnostics must identify its word offset");
}

bool reflects_entry_point_and_stage_interface()
{
    const std::vector<std::uint32_t> module = {
        0x07230203u, 0x00010600u,
        0u,          6u,
        0u,          (6u << 16u) | 15u,
        4u,          1u,
        0x6e69616du, 0u,
        5u,          (4u << 16u) | 5u,
        5u,          0x6f6c6f63u,
        0x00000072u, (4u << 16u) | 71u,
        5u,          30u,
        0u,          (4u << 16u) | 59u,
        4u,          5u,
        3u,
    };

    R5SpirvMetadata metadata;
    std::string diagnostics;
    return expect(reflect_r5_spirv(module, metadata, diagnostics),
                  "valid stage interfaces must reflect") &&
           expect(diagnostics.empty(), "successful reflection must not retain diagnostics") &&
           expect(metadata.stage == xray::render::r5::R5ShaderStage::Fragment,
                  "execution model must map to the R5 shader stage") &&
           expect(metadata.entry_point == "main", "entry-point name must be retained") &&
           expect(metadata.interface_variables.size() == 1,
                  "entry-point interface IDs must select reflected variables") &&
           expect(metadata.interface_variables[0].name == "color" &&
                      metadata.interface_variables[0].storage_class ==
                          xray::render::r5::R5SpirvStorageClass::Output &&
                      metadata.interface_variables[0].location == 0,
                  "stage output name, storage class, and location must be retained");
}

bool reflects_descriptor_and_block_layout()
{
    const std::vector<std::uint32_t> module = {
        0x07230203u,
        0x00010600u,
        0u,
        14u,
        0u,
        (3u << 16u) | 22u,
        1u,
        32u,
        (3u << 16u) | 30u,
        2u,
        1u,
        (5u << 16u) | 6u,
        2u,
        0u,
        0x756c6176u,
        0x00000065u,
        (5u << 16u) | 72u,
        2u,
        0u,
        35u,
        0u,
        (3u << 16u) | 71u,
        2u,
        2u,
        (4u << 16u) | 32u,
        3u,
        2u,
        2u,
        (4u << 16u) | 59u,
        3u,
        4u,
        2u,
        (4u << 16u) | 5u,
        4u,
        0x626f6c47u,
        0x00736c61u,
        (4u << 16u) | 71u,
        4u,
        34u,
        0u,
        (4u << 16u) | 71u,
        4u,
        33u,
        2u,
        (9u << 16u) | 25u,
        5u,
        1u,
        1u,
        0u,
        0u,
        0u,
        1u,
        0u,
        (3u << 16u) | 27u,
        6u,
        5u,
        (4u << 16u) | 21u,
        7u,
        32u,
        0u,
        (4u << 16u) | 43u,
        7u,
        8u,
        4u,
        (4u << 16u) | 28u,
        9u,
        6u,
        8u,
        (4u << 16u) | 32u,
        10u,
        0u,
        9u,
        (4u << 16u) | 59u,
        10u,
        11u,
        0u,
        (4u << 16u) | 5u,
        11u,
        0x78657473u,
        0x00000000u,
        (4u << 16u) | 71u,
        11u,
        34u,
        1u,
        (4u << 16u) | 71u,
        11u,
        33u,
        3u,
        (4u << 16u) | 32u,
        12u,
        12u,
        2u,
        (4u << 16u) | 59u,
        12u,
        13u,
        12u,
        (4u << 16u) | 5u,
        13u,
        0x61746164u,
        0u,
        (4u << 16u) | 71u,
        13u,
        34u,
        1u,
        (4u << 16u) | 71u,
        13u,
        33u,
        4u,
    };

    R5SpirvMetadata metadata;
    std::string diagnostics;
    if (!expect(reflect_r5_spirv(module, metadata, diagnostics),
                "descriptor layouts must reflect") ||
        !expect(metadata.descriptors.size() == 3,
                "every set/binding-decorated variable must be reflected"))
    {
        return false;
    }

    const auto& constants = metadata.descriptors[0];
    const auto& textures = metadata.descriptors[1];
    const auto& storage = metadata.descriptors[2];
    return expect(constants.name == "Globals" && constants.descriptor_set == 0 &&
                      constants.binding == 2 &&
                      constants.kind == xray::render::r5::R5SpirvDescriptorKind::UniformBuffer &&
                      constants.block_size == 4 && constants.members.size() == 1 &&
                      constants.members[0].name == "value" && constants.members[0].offset == 0 &&
                      constants.members[0].size == 4,
                  "uniform block names, offsets, and sizes must be retained") &&
           expect(
               textures.name == "stex" && textures.descriptor_set == 1 && textures.binding == 3 &&
                   textures.kind == xray::render::r5::R5SpirvDescriptorKind::CombinedImageSampler &&
                   textures.array_count == 4,
               "descriptor kind and fixed array count must be retained") &&
           expect(storage.name == "data" && storage.descriptor_set == 1 &&
                      storage.binding == 4 &&
                      storage.kind == xray::render::r5::R5SpirvDescriptorKind::StorageBuffer &&
                      storage.block_size == 4,
                  "storage-buffer blocks must retain their exact layout");
}

bool reflects_push_constant_ranges()
{
    const std::vector<std::uint32_t> module = {
        0x07230203u,
        0x00010600u,
        0u,
        6u,
        0u,
        (3u << 16u) | 22u,
        1u,
        32u,
        (4u << 16u) | 23u,
        2u,
        1u,
        4u,
        (4u << 16u) | 30u,
        3u,
        1u,
        2u,
        (5u << 16u) | 6u,
        3u,
        0u,
        0x656d6974u,
        0u,
        (5u << 16u) | 6u,
        3u,
        1u,
        0x6f6c6f63u,
        0x00000072u,
        (5u << 16u) | 72u,
        3u,
        0u,
        35u,
        0u,
        (5u << 16u) | 72u,
        3u,
        1u,
        35u,
        16u,
        (4u << 16u) | 32u,
        4u,
        9u,
        3u,
        (4u << 16u) | 59u,
        4u,
        5u,
        9u,
    };

    R5SpirvMetadata metadata;
    std::string diagnostics;
    return expect(reflect_r5_spirv(module, metadata, diagnostics), "push constants must reflect") &&
           expect(metadata.push_constants.size() == 1,
                  "push-constant variables must produce one range") &&
           expect(metadata.push_constants[0].offset == 0 && metadata.push_constants[0].size == 32 &&
                      metadata.push_constants[0].members.size() == 2 &&
                      metadata.push_constants[0].members[0].name == "time" &&
                      metadata.push_constants[0].members[0].offset == 0 &&
                      metadata.push_constants[0].members[0].size == 4 &&
                      metadata.push_constants[0].members[1].name == "color" &&
                      metadata.push_constants[0].members[1].offset == 16 &&
                      metadata.push_constants[0].members[1].size == 16,
                  "push-constant offsets, span, and members must be retained");
}

bool reflects_real_dxc_r4_fragment()
{
    static constexpr std::uint32_t words[] = {
#include "../../src/Layers/xrRenderPC_R5/Shaders/canonical_deffer_base_flat.frag.spv.inc"
    };

    R5SpirvMetadata metadata;
    std::string diagnostics;
    if (!expect(reflect_r5_spirv(words, metadata, diagnostics),
                "the checked-in DXC R4 fragment fixture must reflect") ||
        !expect(metadata.stage == xray::render::r5::R5ShaderStage::Fragment &&
                    metadata.entry_point == "main",
                "the real fixture must preserve its fragment entry point") ||
        !expect(metadata.interface_variables.size() == 5,
                "the real fixture must expose all location-decorated stage IO") ||
        !expect(metadata.descriptors.size() == 3,
                "the real fixture must expose its cbuffer, sampler, and image"))
    {
        return false;
    }

    const auto& constants = metadata.descriptors[0];
    const auto& sampler = metadata.descriptors[1];
    const auto& image = metadata.descriptors[2];
    return expect(constants.name == "dynamic_transforms" && constants.descriptor_set == 0 &&
                      constants.binding == 0 &&
                      constants.kind == xray::render::r5::R5SpirvDescriptorKind::UniformBuffer &&
                      constants.block_size == 224 && constants.members.size() == 7 &&
                      constants.members[1].name == "m_WV" && constants.members[1].offset == 64 &&
                      constants.members[1].size == 48,
                  "DXC matrix strides and exact cbuffer offsets must survive "
                  "reflection") &&
           expect(sampler.name == "smp_base" && sampler.binding == 6 &&
                      sampler.kind == xray::render::r5::R5SpirvDescriptorKind::Sampler,
                  "DXC separate samplers must remain separate samplers") &&
           expect(image.name == "s_base" && image.binding == 7 &&
                      image.kind == xray::render::r5::R5SpirvDescriptorKind::SampledImage,
                  "DXC separate images must remain sampled images");
}

bool rejects_duplicate_decorations()
{
    const std::vector<std::uint32_t> module = {
        0x07230203u, 0x00010600u,       0u, 2u,  0u, (4u << 16u) | 71u, 1u, 33u,
        3u,          (4u << 16u) | 71u, 1u, 33u, 4u,
    };
    R5SpirvMetadata metadata;
    std::string diagnostics;
    return expect(!reflect_r5_spirv(module, metadata, diagnostics),
                  "duplicate binding decorations must be rejected") &&
           expect(diagnostics == "SPIR-V ID 1 has a duplicate Binding decoration",
                  "duplicate-decoration diagnostics must identify the ID and "
                  "decoration");
}

bool rejects_unsupported_descriptor_types()
{
    const std::vector<std::uint32_t> module = {
        0x07230203u, 0x00010600u, 0u, 4u, 0u, (4u << 16u) | 32u, 1u, 0u, 2u,
        (4u << 16u) | 59u, 1u, 3u, 0u, (4u << 16u) | 71u, 3u, 34u, 0u,
        (4u << 16u) | 71u, 3u, 33u, 5u,
    };
    R5SpirvMetadata metadata;
    std::string diagnostics;
    return expect(!reflect_r5_spirv(module, metadata, diagnostics),
                  "decorated unsupported descriptor types must be rejected") &&
           expect(diagnostics ==
                      "SPIR-V descriptor at set 0 binding 5 has an unsupported descriptor type",
                  "unsupported descriptors must identify their exact slot");
}

xray::render::r5::R5SpirvDescriptor descriptor(std::uint32_t binding, std::uint32_t size)
{
    xray::render::r5::R5SpirvDescriptor result;
    result.name = "globals";
    result.binding = binding;
    result.kind = xray::render::r5::R5SpirvDescriptorKind::UniformBuffer;
    result.block_size = size;
    result.members.push_back({"value", 0, size});
    return result;
}

bool validates_program_layout_contracts()
{
    R5SpirvMetadata vertex;
    vertex.stage = xray::render::r5::R5ShaderStage::Vertex;
    vertex.entry_point = "main";
    vertex.descriptors.push_back(descriptor(0, 64));

    R5SpirvMetadata fragment;
    fragment.stage = xray::render::r5::R5ShaderStage::Fragment;
    fragment.entry_point = "main";
    fragment.descriptors.push_back(descriptor(0, 64));

    const std::vector<R5SpirvMetadata> compatible = {vertex, fragment};
    const std::vector<xray::render::r5::R5RequiredProgramResource> required = {
        {0, 0, xray::render::r5::R5SpirvDescriptorKind::UniformBuffer, "frame constants",
         "globals"},
    };
    xray::render::r5::R5ProgramLayout layout;
    std::string diagnostics;
    if (!expect(
            xray::render::r5::build_r5_program_layout(compatible, required, layout, diagnostics),
            "compatible cross-stage bindings must merge") ||
        !expect(layout.descriptors.size() == 1 &&
                    layout.descriptors[0].stages ==
                        (xray::render::r5::r5_shader_stage_bit(
                             xray::render::r5::R5ShaderStage::Vertex) |
                         xray::render::r5::r5_shader_stage_bit(
                             xray::render::r5::R5ShaderStage::Fragment)),
                "merged bindings must retain every consuming stage"))
    {
        return false;
    }

    auto wrong_name = required;
    wrong_name[0].shader_resource_name = "wrong_globals";
    if (!expect(!xray::render::r5::build_r5_program_layout(
                    compatible, wrong_name, layout, diagnostics),
                "typed R5 semantics must validate their reflected HLSL resource name") ||
        !expect(diagnostics.find("expected wrong_globals, reflected globals") !=
                    std::string::npos,
                "HLSL name mismatches must report expected and reflected names"))
    {
        return false;
    }

    fragment.descriptors[0] = descriptor(0, 80);
    const std::vector<R5SpirvMetadata> conflicting = {vertex, fragment};
    if (!expect(!xray::render::r5::build_r5_program_layout(conflicting, {}, layout, diagnostics),
                "constant-layout disagreement must be rejected") ||
        !expect(diagnostics.find("set 0 binding 0") != std::string::npos,
                "binding conflicts must identify the descriptor slot"))
    {
        return false;
    }

    const std::vector<xray::render::r5::R5RequiredProgramResource> missing_required = {
        {0, 1, xray::render::r5::R5SpirvDescriptorKind::SampledImage, "scene image", "s_scene"},
    };
    return expect(!xray::render::r5::build_r5_program_layout(std::span{&vertex, 1},
                                                             missing_required, layout, diagnostics),
                  "missing required resources must be rejected") &&
           expect(diagnostics.find("set 0 binding 1") != std::string::npos,
                  "missing-resource diagnostics must identify the descriptor slot");
}
} // namespace r5_spirv_metadata_tests

int R5SpirvMetadataTests(int, char**)
{
    using namespace r5_spirv_metadata_tests;

    if (!rejects_malformed_modules() || !reflects_entry_point_and_stage_interface() ||
        !reflects_descriptor_and_block_layout() || !reflects_push_constant_ranges() ||
        !reflects_real_dxc_r4_fragment() || !rejects_duplicate_decorations() ||
        !rejects_unsupported_descriptor_types() ||
        !validates_program_layout_contracts())
        return EXIT_FAILURE;
    std::cout << "R5 SPIR-V metadata tests passed\n";
    return EXIT_SUCCESS;
}
