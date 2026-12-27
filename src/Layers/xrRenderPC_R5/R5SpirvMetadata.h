#pragma once

#include "R5ShaderProgram.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
enum class R5SpirvStorageClass
{
    Input,
    Output,
};

enum class R5SpirvDescriptorKind
{
    Sampler,
    SampledImage,
    StorageImage,
    CombinedImageSampler,
    UniformBuffer,
    StorageBuffer,
};

struct R5SpirvInterfaceVariable
{
    std::string name;
    R5SpirvStorageClass storage_class = R5SpirvStorageClass::Input;
    std::uint32_t location = 0;
    std::uint32_t component = 0;
    std::uint32_t index = 0;
};

struct R5SpirvBlockMember
{
    std::string name;
    std::uint32_t offset = 0;
    std::uint32_t size = 0;

    bool operator==(const R5SpirvBlockMember&) const = default;
};

struct R5SpirvDescriptor
{
    std::string name;
    std::uint32_t descriptor_set = 0;
    std::uint32_t binding = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
    std::uint32_t array_count = 1;
    std::uint32_t block_size = 0;
    std::vector<R5SpirvBlockMember> members;
};

struct R5SpirvPushConstantRange
{
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
    std::vector<R5SpirvBlockMember> members;
};

struct R5SpirvMetadata
{
    std::optional<R5ShaderStage> stage;
    std::string entry_point;
    std::vector<R5SpirvInterfaceVariable> interface_variables;
    std::vector<R5SpirvDescriptor> descriptors;
    std::vector<R5SpirvPushConstantRange> push_constants;
};

bool reflect_r5_spirv(std::span<const std::uint32_t> words, R5SpirvMetadata& metadata,
                      std::string& diagnostics);
} // namespace xray::render::r5
