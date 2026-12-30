#include "R5SpirvMetadata.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace xray::render::r5
{
namespace
{
constexpr std::uint32_t SpirvMagic = 0x07230203u;
constexpr std::size_t SpirvHeaderWords = 5;
constexpr std::uint16_t OpName = 5;
constexpr std::uint16_t OpMemberName = 6;
constexpr std::uint16_t OpEntryPoint = 15;
constexpr std::uint16_t OpTypeInt = 21;
constexpr std::uint16_t OpTypeFloat = 22;
constexpr std::uint16_t OpTypeVector = 23;
constexpr std::uint16_t OpTypeMatrix = 24;
constexpr std::uint16_t OpTypeImage = 25;
constexpr std::uint16_t OpTypeSampler = 26;
constexpr std::uint16_t OpTypeSampledImage = 27;
constexpr std::uint16_t OpTypeArray = 28;
constexpr std::uint16_t OpTypeRuntimeArray = 29;
constexpr std::uint16_t OpTypeStruct = 30;
constexpr std::uint16_t OpTypePointer = 32;
constexpr std::uint16_t OpConstant = 43;
constexpr std::uint16_t OpVariable = 59;
constexpr std::uint16_t OpDecorate = 71;
constexpr std::uint16_t OpMemberDecorate = 72;
constexpr std::uint32_t DecorationBlock = 2;
constexpr std::uint32_t DecorationBufferBlock = 3;
constexpr std::uint32_t DecorationArrayStride = 6;
constexpr std::uint32_t DecorationMatrixStride = 7;
constexpr std::uint32_t DecorationLocation = 30;
constexpr std::uint32_t DecorationComponent = 31;
constexpr std::uint32_t DecorationIndex = 32;
constexpr std::uint32_t DecorationBinding = 33;
constexpr std::uint32_t DecorationDescriptorSet = 34;
constexpr std::uint32_t DecorationOffset = 35;
constexpr std::uint32_t StorageClassUniformConstant = 0;
constexpr std::uint32_t StorageClassInput = 1;
constexpr std::uint32_t StorageClassUniform = 2;
constexpr std::uint32_t StorageClassOutput = 3;
constexpr std::uint32_t StorageClassPushConstant = 9;
constexpr std::uint32_t StorageClassStorageBuffer = 12;

enum class TypeKind
{
    Unknown,
    Integer,
    Float,
    Vector,
    Matrix,
    Image,
    Sampler,
    SampledImage,
    Array,
    RuntimeArray,
    Structure,
    Pointer,
};

struct Type
{
    TypeKind kind = TypeKind::Unknown;
    std::uint32_t element_type = 0;
    std::uint32_t count = 0;
    std::uint32_t length_id = 0;
    std::uint32_t width = 0;
    std::uint32_t storage_class = 0;
    std::uint32_t sampled = 0;
    std::vector<std::uint32_t> member_types;
};

struct Variable
{
    bool declared = false;
    std::uint32_t result_type = 0;
    std::uint32_t storage_class = 0;
};

bool decode_string(std::span<const std::uint32_t> instruction, std::size_t first_word,
                   std::string& value, std::size_t& next_word)
{
    value.clear();
    for (std::size_t index = first_word; index < instruction.size(); ++index)
    {
        const std::uint32_t word = instruction[index];
        for (unsigned shift = 0; shift != 32; shift += 8)
        {
            const char character = static_cast<char>((word >> shift) & 0xffu);
            if (character == '\0')
            {
                next_word = index + 1;
                return true;
            }
            value.push_back(character);
        }
    }
    return false;
}

std::optional<R5ShaderStage> shader_stage(std::uint32_t execution_model)
{
    switch (execution_model)
    {
    case 0:
        return R5ShaderStage::Vertex;
    case 1:
        return R5ShaderStage::TessellationControl;
    case 2:
        return R5ShaderStage::TessellationEvaluation;
    case 3:
        return R5ShaderStage::Geometry;
    case 4:
        return R5ShaderStage::Fragment;
    case 5:
        return R5ShaderStage::Compute;
    default:
        return std::nullopt;
    }
}

bool set_decoration(std::optional<std::uint32_t>& slot, std::uint32_t target, const char* name,
                    std::uint32_t value, std::string& diagnostics)
{
    if (slot)
    {
        diagnostics = "SPIR-V ID ";
        diagnostics += std::to_string(target);
        diagnostics += " has a duplicate ";
        diagnostics += name;
        diagnostics += " decoration";
        return false;
    }
    slot = value;
    return true;
}
} // namespace

bool reflect_r5_spirv(std::span<const std::uint32_t> words, R5SpirvMetadata& metadata,
                      std::string& diagnostics)
{
    metadata = {};
    diagnostics.clear();
    if (words.size() < SpirvHeaderWords)
    {
        diagnostics = "SPIR-V module is shorter than its header";
        return false;
    }
    if (words[0] != SpirvMagic)
    {
        diagnostics = "SPIR-V module has an invalid magic number";
        return false;
    }

    const std::uint32_t bound = words[3];
    if (bound == 0 || bound > 0x01000000u)
    {
        diagnostics = "SPIR-V module has an invalid ID bound";
        return false;
    }
    std::vector<std::string> names(bound);
    std::vector<std::optional<std::uint32_t>> locations(bound);
    std::vector<std::optional<std::uint32_t>> components(bound);
    std::vector<std::optional<std::uint32_t>> indices(bound);
    std::vector<std::optional<std::uint32_t>> descriptor_sets(bound);
    std::vector<std::optional<std::uint32_t>> bindings(bound);
    std::vector<std::optional<std::uint32_t>> constants(bound);
    std::vector<std::uint32_t> array_strides(bound);
    std::vector<bool> blocks(bound);
    std::vector<bool> buffer_blocks(bound);
    std::vector<Type> types(bound);
    std::vector<Variable> variables(bound);
    std::vector<std::vector<std::string>> member_names(bound);
    std::vector<std::vector<std::optional<std::uint32_t>>> member_offsets(bound);
    std::vector<std::vector<std::optional<std::uint32_t>>> member_matrix_strides(bound);
    std::vector<std::uint32_t> interface_ids;

    for (std::size_t offset = SpirvHeaderWords; offset < words.size();)
    {
        const std::uint32_t word_count = words[offset] >> 16u;
        const std::uint16_t opcode = static_cast<std::uint16_t>(words[offset] & 0xffffu);
        if (word_count == 0)
        {
            diagnostics = "SPIR-V instruction at word ";
            diagnostics += std::to_string(offset);
            diagnostics += " has zero word count";
            return false;
        }
        if (word_count > words.size() - offset)
        {
            diagnostics = "SPIR-V instruction at word ";
            diagnostics += std::to_string(offset);
            diagnostics += " extends past the module";
            return false;
        }

        const std::span<const std::uint32_t> instruction = words.subspan(offset, word_count);
        if (opcode == OpName && word_count >= 3)
        {
            const std::uint32_t target = instruction[1];
            std::size_t next_word = 0;
            if (target < bound)
                decode_string(instruction, 2, names[target], next_word);
        }
        else if (opcode == OpMemberName && word_count >= 4)
        {
            const std::uint32_t target = instruction[1];
            const std::uint32_t member = instruction[2];
            if (target < bound)
            {
                if (member_names[target].size() <= member)
                    member_names[target].resize(member + 1);
                std::size_t next_word = 0;
                decode_string(instruction, 3, member_names[target][member], next_word);
            }
        }
        else if (opcode == OpEntryPoint && word_count >= 4)
        {
            metadata.stage = shader_stage(instruction[1]);
            std::size_t first_interface = 0;
            if (!metadata.stage ||
                !decode_string(instruction, 3, metadata.entry_point, first_interface))
            {
                diagnostics = "SPIR-V entry point is malformed or unsupported";
                return false;
            }
            interface_ids.assign(instruction.begin() + first_interface, instruction.end());
        }
        else if ((opcode == OpTypeInt || opcode == OpTypeFloat) && word_count >= 3)
        {
            const std::uint32_t result_id = instruction[1];
            if (result_id < bound)
            {
                types[result_id].kind = opcode == OpTypeInt ? TypeKind::Integer : TypeKind::Float;
                types[result_id].width = instruction[2];
            }
        }
        else if ((opcode == OpTypeVector || opcode == OpTypeMatrix) && word_count >= 4)
        {
            const std::uint32_t result_id = instruction[1];
            if (result_id < bound)
            {
                types[result_id].kind =
                    opcode == OpTypeVector ? TypeKind::Vector : TypeKind::Matrix;
                types[result_id].element_type = instruction[2];
                types[result_id].count = instruction[3];
            }
        }
        else if (opcode == OpTypeImage && word_count >= 9)
        {
            const std::uint32_t result_id = instruction[1];
            if (result_id < bound)
            {
                types[result_id].kind = TypeKind::Image;
                types[result_id].element_type = instruction[2];
                types[result_id].sampled = instruction[7];
            }
        }
        else if ((opcode == OpTypeSampler || opcode == OpTypeSampledImage) &&
                 word_count >= (opcode == OpTypeSampler ? 2u : 3u))
        {
            const std::uint32_t result_id = instruction[1];
            if (result_id < bound)
            {
                types[result_id].kind =
                    opcode == OpTypeSampler ? TypeKind::Sampler : TypeKind::SampledImage;
                if (opcode == OpTypeSampledImage)
                    types[result_id].element_type = instruction[2];
            }
        }
        else if ((opcode == OpTypeArray || opcode == OpTypeRuntimeArray) &&
                 word_count >= (opcode == OpTypeArray ? 4u : 3u))
        {
            const std::uint32_t result_id = instruction[1];
            if (result_id < bound)
            {
                types[result_id].kind =
                    opcode == OpTypeArray ? TypeKind::Array : TypeKind::RuntimeArray;
                types[result_id].element_type = instruction[2];
                if (opcode == OpTypeArray)
                    types[result_id].length_id = instruction[3];
            }
        }
        else if (opcode == OpTypeStruct && word_count >= 2)
        {
            const std::uint32_t result_id = instruction[1];
            if (result_id < bound)
            {
                types[result_id].kind = TypeKind::Structure;
                types[result_id].member_types.assign(instruction.begin() + 2, instruction.end());
            }
        }
        else if (opcode == OpTypePointer && word_count >= 4)
        {
            const std::uint32_t result_id = instruction[1];
            if (result_id < bound)
            {
                types[result_id].kind = TypeKind::Pointer;
                types[result_id].storage_class = instruction[2];
                types[result_id].element_type = instruction[3];
            }
        }
        else if (opcode == OpConstant && word_count >= 4)
        {
            const std::uint32_t result_id = instruction[2];
            if (result_id < bound)
                constants[result_id] = instruction[3];
        }
        else if (opcode == OpVariable && word_count >= 4)
        {
            const std::uint32_t result_id = instruction[2];
            if (result_id < bound)
            {
                variables[result_id].declared = true;
                variables[result_id].result_type = instruction[1];
                variables[result_id].storage_class = instruction[3];
            }
        }
        else if (opcode == OpDecorate && word_count >= 3)
        {
            const std::uint32_t target = instruction[1];
            if (target < bound)
            {
                const std::uint32_t decoration = instruction[2];
                if (decoration == DecorationBlock)
                    blocks[target] = true;
                else if (decoration == DecorationBufferBlock)
                    buffer_blocks[target] = true;
                else if (word_count >= 4 && decoration == DecorationArrayStride)
                    array_strides[target] = instruction[3];
                else if (word_count >= 4 && decoration == DecorationLocation &&
                         !set_decoration(locations[target], target, "Location", instruction[3],
                                         diagnostics))
                    return false;
                else if (word_count >= 4 && decoration == DecorationComponent &&
                         !set_decoration(components[target], target, "Component", instruction[3],
                                         diagnostics))
                    return false;
                else if (word_count >= 4 && decoration == DecorationIndex &&
                         !set_decoration(indices[target], target, "Index", instruction[3],
                                         diagnostics))
                    return false;
                else if (word_count >= 4 && decoration == DecorationBinding &&
                         !set_decoration(bindings[target], target, "Binding", instruction[3],
                                         diagnostics))
                    return false;
                else if (word_count >= 4 && decoration == DecorationDescriptorSet &&
                         !set_decoration(descriptor_sets[target], target, "DescriptorSet",
                                         instruction[3], diagnostics))
                    return false;
            }
        }
        else if (opcode == OpMemberDecorate && word_count >= 5)
        {
            const std::uint32_t target = instruction[1];
            const std::uint32_t member = instruction[2];
            if (target < bound)
            {
                auto* decorations = instruction[3] == DecorationOffset ? &member_offsets
                                    : instruction[3] == DecorationMatrixStride
                                        ? &member_matrix_strides
                                        : nullptr;
                if (decorations)
                {
                    if ((*decorations)[target].size() <= member)
                        (*decorations)[target].resize(member + 1);
                    auto& slot = (*decorations)[target][member];
                    const char* name =
                        instruction[3] == DecorationOffset ? "Offset" : "MatrixStride";
                    if (!set_decoration(slot, target, name, instruction[4], diagnostics))
                        return false;
                }
            }
        }
        offset += word_count;
    }

    for (const std::uint32_t id : interface_ids)
    {
        if (id >= bound || !variables[id].declared || !locations[id])
            continue;
        if (variables[id].storage_class != StorageClassInput &&
            variables[id].storage_class != StorageClassOutput)
        {
            continue;
        }

        R5SpirvInterfaceVariable reflected;
        reflected.name = names[id];
        reflected.storage_class = variables[id].storage_class == StorageClassInput
                                      ? R5SpirvStorageClass::Input
                                      : R5SpirvStorageClass::Output;
        reflected.location = *locations[id];
        reflected.component = components[id].value_or(0);
        reflected.index = indices[id].value_or(0);
        metadata.interface_variables.push_back(std::move(reflected));
    }

    std::vector<bool> calculating(bound);
    const std::function<std::uint32_t(std::uint32_t)> type_size =
        [&](std::uint32_t id) -> std::uint32_t
    {
        if (id >= bound || calculating[id])
            return 0;
        calculating[id] = true;
        const Type& type = types[id];
        std::uint32_t size = 0;
        if (type.kind == TypeKind::Integer || type.kind == TypeKind::Float)
            size = type.width / 8u;
        else if (type.kind == TypeKind::Vector || type.kind == TypeKind::Matrix)
            size = type_size(type.element_type) * type.count;
        else if (type.kind == TypeKind::Array)
        {
            const std::uint32_t count =
                type.length_id < bound ? constants[type.length_id].value_or(0) : 0;
            const std::uint32_t stride =
                array_strides[id] ? array_strides[id] : type_size(type.element_type);
            size = stride * count;
        }
        else if (type.kind == TypeKind::Structure)
        {
            for (std::size_t member = 0; member < type.member_types.size(); ++member)
            {
                const std::uint32_t offset =
                    member < member_offsets[id].size() && member_offsets[id][member]
                        ? *member_offsets[id][member]
                        : size;
                const Type& member_type = types[type.member_types[member]];
                std::uint32_t member_size = type_size(type.member_types[member]);
                if (member_type.kind == TypeKind::Matrix &&
                    member < member_matrix_strides[id].size() && member_matrix_strides[id][member])
                {
                    member_size = *member_matrix_strides[id][member] * member_type.count;
                }
                size = std::max(size, offset + member_size);
            }
        }
        calculating[id] = false;
        return size;
    };

    for (std::uint32_t id = 0; id < bound; ++id)
    {
        if (!variables[id].declared || !descriptor_sets[id] || !bindings[id])
            continue;
        const std::uint32_t pointer_id = variables[id].result_type;
        if (pointer_id >= bound || types[pointer_id].kind != TypeKind::Pointer)
        {
            diagnostics = "SPIR-V descriptor variable has an invalid pointer type";
            return false;
        }

        std::uint32_t type_id = types[pointer_id].element_type;
        std::uint32_t array_count = 1;
        while (type_id < bound && (types[type_id].kind == TypeKind::Array ||
                                   types[type_id].kind == TypeKind::RuntimeArray))
        {
            if (types[type_id].kind == TypeKind::RuntimeArray)
                array_count = 0;
            else if (array_count != 0)
            {
                const std::uint32_t length_id = types[type_id].length_id;
                array_count *= length_id < bound ? constants[length_id].value_or(0) : 0;
            }
            type_id = types[type_id].element_type;
        }
        if (type_id >= bound)
        {
            diagnostics = "SPIR-V descriptor variable has an invalid element type";
            return false;
        }

        std::optional<R5SpirvDescriptorKind> kind;
        const Type& type = types[type_id];
        if (variables[id].storage_class == StorageClassUniform &&
            type.kind == TypeKind::Structure && blocks[type_id])
            kind = R5SpirvDescriptorKind::UniformBuffer;
        else if ((variables[id].storage_class == StorageClassUniform &&
                  type.kind == TypeKind::Structure && buffer_blocks[type_id]) ||
                 (variables[id].storage_class == StorageClassStorageBuffer &&
                  type.kind == TypeKind::Structure))
            kind = R5SpirvDescriptorKind::StorageBuffer;
        else if (variables[id].storage_class == StorageClassUniformConstant)
        {
            if (type.kind == TypeKind::Sampler)
                kind = R5SpirvDescriptorKind::Sampler;
            else if (type.kind == TypeKind::SampledImage)
                kind = R5SpirvDescriptorKind::CombinedImageSampler;
            else if (type.kind == TypeKind::Image && type.sampled == 2)
                kind = R5SpirvDescriptorKind::StorageImage;
            else if (type.kind == TypeKind::Image)
                kind = R5SpirvDescriptorKind::SampledImage;
        }
        if (!kind)
        {
            diagnostics = "SPIR-V descriptor at set ";
            diagnostics += std::to_string(*descriptor_sets[id]);
            diagnostics += " binding ";
            diagnostics += std::to_string(*bindings[id]);
            diagnostics += " has an unsupported descriptor type";
            return false;
        }

        R5SpirvDescriptor descriptor;
        descriptor.name = names[id];
        descriptor.descriptor_set = *descriptor_sets[id];
        descriptor.binding = *bindings[id];
        descriptor.kind = *kind;
        descriptor.array_count = array_count;
        if (type.kind == TypeKind::Structure)
        {
            descriptor.block_size = type_size(type_id);
            for (std::size_t member = 0; member < type.member_types.size(); ++member)
            {
                R5SpirvBlockMember reflected_member;
                if (member < member_names[type_id].size())
                    reflected_member.name = member_names[type_id][member];
                if (member < member_offsets[type_id].size() && member_offsets[type_id][member])
                    reflected_member.offset = *member_offsets[type_id][member];
                reflected_member.size = type_size(type.member_types[member]);
                const Type& member_type = types[type.member_types[member]];
                if (member_type.kind == TypeKind::Matrix &&
                    member < member_matrix_strides[type_id].size() &&
                    member_matrix_strides[type_id][member])
                {
                    reflected_member.size =
                        *member_matrix_strides[type_id][member] * member_type.count;
                }
                descriptor.members.push_back(std::move(reflected_member));
            }
        }
        metadata.descriptors.push_back(std::move(descriptor));
    }
    std::ranges::sort(metadata.descriptors, {}, [](const auto& descriptor)
                      { return std::pair{descriptor.descriptor_set, descriptor.binding}; });
    // HLSL has two types for samplers, so a shader that also compares declares them twice.
    const auto repeated = std::ranges::unique(metadata.descriptors, [](const auto& left, const auto& right) {
        return left.kind == R5SpirvDescriptorKind::Sampler && right.kind == left.kind &&
            left.descriptor_set == right.descriptor_set && left.binding == right.binding &&
            left.array_count == right.array_count && left.name == right.name;
    });
    metadata.descriptors.erase(repeated.begin(), repeated.end());

    for (std::uint32_t id = 0; id < bound; ++id)
    {
        if (!variables[id].declared || variables[id].storage_class != StorageClassPushConstant)
            continue;
        const std::uint32_t pointer_id = variables[id].result_type;
        if (pointer_id >= bound || types[pointer_id].kind != TypeKind::Pointer)
            continue;
        const std::uint32_t type_id = types[pointer_id].element_type;
        if (type_id >= bound || types[type_id].kind != TypeKind::Structure)
            continue;

        R5SpirvPushConstantRange range;
        std::uint32_t end = 0;
        bool has_offset = false;
        for (std::size_t member = 0; member < types[type_id].member_types.size(); ++member)
        {
            R5SpirvBlockMember reflected_member;
            if (member < member_names[type_id].size())
                reflected_member.name = member_names[type_id][member];
            if (member < member_offsets[type_id].size() && member_offsets[type_id][member])
            {
                reflected_member.offset = *member_offsets[type_id][member];
                if (!has_offset)
                {
                    range.offset = reflected_member.offset;
                    has_offset = true;
                }
                else
                    range.offset = std::min(range.offset, reflected_member.offset);
            }
            reflected_member.size = type_size(types[type_id].member_types[member]);
            end = std::max(end, reflected_member.offset + reflected_member.size);
            range.members.push_back(std::move(reflected_member));
        }
        range.size = end >= range.offset ? end - range.offset : 0;
        metadata.push_constants.push_back(std::move(range));
    }
    return true;
}
} // namespace xray::render::r5
