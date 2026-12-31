#include "R5RenderGraph.h"
#include "R5RenderGraphLayout.h"
#include "R5RenderGraphRuntime.h"
#include "R5RenderGraphResources.h"
#include "R5RenderGraphRendering.h"
#include "R5RenderGraphSynchronization.h"
#include "R5RenderGraphShaderCompiler.h"
#include "R5RenderGraphShaderContract.h"
#include "R5GameplayScene.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace r5_gameplay_abi_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

bool load_document(std::filesystem::path& root, std::string_view path,
    R5RenderGraphSourceDocument& document);

bool rain_particle_abi_is_stable()
{
    return expect(sizeof(R5GpuRainDropRecord) == 80U,
               "a persistent rain drop must occupy five 16-byte vectors") &&
        expect(offsetof(R5GpuRainDropRecord, variation) == 64U,
            "rain variation and epoch data must start at byte 64") &&
        expect(sizeof(R5GpuRainSplashRecord) == 32U,
            "a persistent rain splash must occupy two 16-byte vectors");
}

bool rain_simulation_source_retains_r4_behavior_contracts()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphSourceDocument simulation;
    if (!expect(load_document(root, "r5/environment/rain_simulate.hlsl",
                    simulation),
            "the persistent rain simulation source must be readable"))
    {
        return false;
    }
    const std::string& source = simulation.contents;
    return expect(source.find("drop.previousAndSpeed.xyz") !=
                      std::string::npos &&
                  source.find("previousDepth") != std::string::npos &&
                  source.find("blockerDepth") != std::string::npos,
               "rain collision must retain previous-position crossing state") &&
        expect(source.find("r5_rain_random(seed) >= 0.5") !=
                      std::string::npos,
            "rain impacts must retain the fifty-percent splash rule") &&
        expect(source.find("InterlockedCompareExchange") !=
                      std::string::npos,
            "rain splashes must claim only an empty deterministic slot") &&
        expect(source.find("for (uint probe") == std::string::npos &&
                  source.find("R5_RAIN_SPLASH_PROBE_COUNT") ==
                      std::string::npos,
            "rain splash allocation must have constant work per drop") &&
        expect(source.find("lerp(40.0, 80.0") != std::string::npos &&
                  source.find("clamp(frame.weatherWind.z * 1.5, 0.5, 1.0)") !=
                      std::string::npos,
            "rain speed must retain the R4 random range and raw-wind clamp") &&
        expect(source.find("drop.epoch != frame.rainSimulation.x") ==
                      std::string::npos &&
                  source.find("drop.epoch == frame.rainSimulation.x") !=
                      std::string::npos,
            "rain initialization must use the level-generation epoch");
}

// && and || of HLSL 2016 evaluate both sides. So "index < count && records[index]"
// reads outside of the buffer, which the hardware may answer with a lost device.
bool conditions_do_not_guard_buffer_reads()
{
    const std::regex buffer(R"(StructuredBuffer<\w+>\s+(\w+)\s*;)");
    const std::regex guarded(R"((?:&&|\|\|)[^;{}]*?\b(\w+)\[\s*(?!\d+\s*\])[^\]]+\])");
    std::size_t files = 0;
    const std::filesystem::path root =
        std::filesystem::path(XRAY_R5_TEST_GAME_SHADERS) / "r5";
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
    {
        if (entry.path().extension() != ".hlsl")
            continue;
        ++files;
        std::ifstream input(entry.path(), std::ios::binary);
        const std::string source{std::istreambuf_iterator<char>(input), {}};
        std::set<std::string> buffers;
        for (std::sregex_iterator found(source.begin(), source.end(), buffer), end; found != end;
             ++found)
            buffers.insert((*found)[1]);
        for (std::sregex_iterator found(source.begin(), source.end(), guarded), end; found != end;
             ++found)
        {
            if (!expect(!buffers.contains((*found)[1]),
                    (entry.path().filename().string() + " checks the index of " +
                        (*found)[1].str() + " in the condition that reads it").c_str()))
                return false;
        }
    }
    return expect(files > 20, "the shaders of R5 were not found");
}

bool rain_streak_source_matches_base_r4_shading()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphSourceDocument streaks;
    if (!expect(load_document(root, "r5/environment/rain_streaks.hlsl",
                    streaks),
            "the rain streak source must be readable"))
    {
        return false;
    }
    const std::string& source = streaks.contents;
    return expect(source.find("drops[visibleDropIndices[dropIndex]]") !=
                      std::string::npos,
               "rain streaks must index compacted visible drop records") &&
        expect(source.find("5.0 * (density * 0.5 + 0.5)") !=
                      std::string::npos &&
                  source.find("float width = 0.30;") != std::string::npos,
               "rain geometry must retain R4 fixed length and width") &&
        expect(source.find("texel.a * input.alpha") != std::string::npos &&
                  source.find("fog * fog") == std::string::npos &&
                  source.find("nearFade") == std::string::npos &&
                  source.find("softIntersection") == std::string::npos,
            "base R4 rain alpha must not add fog, near, or intersection fades") &&
        expect(source.find("lerp(0.75, 1.0") == std::string::npos &&
                  source.find("lerp(0.8, 1.0") == std::string::npos,
            "base R4 rain must not randomize width or opacity");
}

bool rain_splash_source_uses_the_r4_detail_mesh()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphSourceDocument splashes;
    R5RenderGraphSourceDocument simulation;
    if (!expect(load_document(root, "r5/environment/rain_splashes.hlsl",
                    splashes) &&
                    load_document(root, "r5/environment/rain_simulate.hlsl",
                        simulation),
            "the rain splash and simulation sources must be readable"))
    {
        return false;
    }
    return expect(splashes.contents.find("r5_vertex_place(vertex)") !=
                      std::string::npos &&
                  splashes.contents.find("r5_vertex_surface(vertex)") !=
                      std::string::npos,
               "rain splashes must pull the uploaded detail-model geometry") &&
        expect(splashes.contents.find("smoothstep(0.92") ==
                      std::string::npos &&
                  splashes.contents.find("corners[6]") == std::string::npos,
            "rain splashes must not retain the procedural radial quad") &&
        expect(simulation.contents.find(
                   "splashCommand.indexCount = frame.rainSimulation.w") !=
                      std::string::npos &&
                  simulation.contents.find("splash.scale = 1.0") !=
                      std::string::npos,
            "rain splash draws must use the asset index count and R4 unit scale");
}

bool rain_visibility_compaction_has_a_separate_reset_dispatch()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphSourceDocument prepare;
    R5RenderGraphSourceDocument cull;
    R5RenderGraphSourceDocument simulation;
    if (!expect(load_document(root, "r5/environment/rain_streak_prepare.hlsl",
                    prepare) &&
                    load_document(root, "r5/environment/rain_streak_cull.hlsl",
                        cull) &&
                    load_document(root, "r5/environment/rain_simulate.hlsl",
                        simulation),
            "rain prepare, cull, and simulation sources must be readable"))
    {
        return false;
    }
    return expect(prepare.contents.find("instanceCount = 0u") !=
                      std::string::npos &&
                  prepare.contents.find("streakCount[0] = rainActive ? 1u : 0u") !=
                      std::string::npos,
               "rain command reset must run in its own prepare dispatch") &&
        expect(cull.contents.find(
                   "InterlockedAdd(streakCommands[0].instanceCount") !=
                      std::string::npos &&
                  cull.contents.find("visibleDropIndices[visibleIndex] = index") !=
                      std::string::npos,
            "rain culling must atomically compact visible drop indices") &&
        expect(simulation.contents.find("streakCommands") == std::string::npos &&
                  simulation.contents.find("streakCount") == std::string::npos,
            "rain simulation must not race the visibility command reset");
}

bool rain_cull_source_filters_unsupported_blockers()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphSourceDocument cull;
    if (!expect(load_document(root, "r5/compute/cull_classify.hlsl", cull),
            "the rain cull source must be readable"))
    {
        return false;
    }
    const std::string& source = cull.contents;
    return expect(source.find("bool staticBlocker") != std::string::npos &&
                  source.find("XRAY_R5_DRAW_DOMAIN_WORLD") !=
                      std::string::npos &&
                  source.find("XRAY_R5_DRAW_DYNAMIC_GEOMETRY") !=
                      std::string::npos &&
                  source.find("XRAY_R5_FAMILY_RIGID_OPAQUE") !=
                      std::string::npos &&
                  source.find("XRAY_R5_FAMILY_TERRAIN") !=
                      std::string::npos,
        "rain culling must reject non-world, dynamic, skinned, and detail draws");
}

bool has_overaligned_load(std::span<const std::byte> spirv,
    std::uint32_t maximum_alignment)
{
    if (spirv.size() % sizeof(std::uint32_t) != 0)
        return true;
    std::vector<std::uint32_t> words(
        spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), spirv.size());
    for (std::size_t index = 5; index < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[index] >> 16U);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[index] & 0xffffU);
        if (word_count == 0 || index + word_count > words.size())
            return true;
        constexpr std::uint16_t OpLoad = 61;
        constexpr std::uint32_t MemoryAccessAligned = 2U;
        if (opcode == OpLoad && word_count >= 6 &&
            (words[index + 4] & MemoryAccessAligned) != 0 &&
            words[index + 5] > maximum_alignment)
        {
            return true;
        }
        index += word_count;
    }
    return false;
}

bool has_builtin(std::span<const std::byte> spirv, std::uint32_t builtin)
{
    if (spirv.size() % sizeof(std::uint32_t) != 0)
        return false;
    std::vector<std::uint32_t> words(
        spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), spirv.size());
    for (std::size_t index = 5; index < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[index] >> 16U);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[index] & 0xffffU);
        if (word_count == 0 || index + word_count > words.size())
            return false;
        constexpr std::uint16_t OpDecorate = 71;
        constexpr std::uint32_t DecorationBuiltIn = 11U;
        if (opcode == OpDecorate && word_count >= 4 &&
            words[index + 2] == DecorationBuiltIn &&
            words[index + 3] == builtin)
        {
            return true;
        }
        index += word_count;
    }
    return false;
}

// Whether SV_Position has the decoration that keeps its value in all pipelines.
bool has_invariant_position(std::span<const std::byte> spirv)
{
    std::vector<std::uint32_t> words(spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), words.size() * sizeof(std::uint32_t));
    std::set<std::uint32_t> positions;
    std::set<std::uint32_t> invariant;
    for (std::size_t index = 5; index < words.size() && words[index] >> 16U != 0;
         index += words[index] >> 16U)
    {
        constexpr std::uint32_t OpDecorate = 71;
        constexpr std::uint32_t DecorationBuiltIn = 11;
        constexpr std::uint32_t DecorationInvariant = 18;
        const std::uint32_t word_count = words[index] >> 16U;
        if ((words[index] & 0xffffU) != OpDecorate || index + word_count > words.size())
            continue;
        if (word_count == 4 && words[index + 2] == DecorationBuiltIn && words[index + 3] == 0)
            positions.insert(words[index + 1]);
        if (word_count == 3 && words[index + 2] == DecorationInvariant)
            invariant.insert(words[index + 1]);
    }
    return positions.size() == 1 && invariant.contains(*positions.begin());
}

// Whether a pixel shader can take away its pixel, as clip() does.
bool can_discard(std::span<const std::byte> spirv)
{
    std::vector<std::uint32_t> words(spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), words.size() * sizeof(std::uint32_t));
    for (std::size_t index = 5; index < words.size() && words[index] >> 16U != 0;
         index += words[index] >> 16U)
    {
        constexpr std::uint32_t OpKill = 252;
        constexpr std::uint32_t OpTerminateInvocation = 4416;
        constexpr std::uint32_t OpDemoteToHelperInvocation = 5380;
        const std::uint32_t opcode = words[index] & 0xffffU;
        if (opcode == OpKill || opcode == OpTerminateInvocation || opcode == OpDemoteToHelperInvocation)
            return true;
    }
    return false;
}

// Whether a pixel can reach a wave operation after a discard. A discard only turns it into a
// helper, and wave operations leave helpers out. So a loop that waits for a wave operation can
// then run forever.
bool waves_follow_discard(std::span<const std::byte> spirv)
{
    std::vector<std::uint32_t> words(spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), words.size() * sizeof(std::uint32_t));
    struct Block
    {
        std::vector<std::uint32_t> next;
        bool wave = false;
        bool discards = false;
        bool wave_after_discard = false;
    };
    std::map<std::uint32_t, Block> blocks;
    Block* block = nullptr;
    bool calls = false;
    for (std::size_t index = 5; index < words.size() && words[index] >> 16U != 0;
         index += words[index] >> 16U)
    {
        const std::uint32_t opcode = words[index] & 0xffffU;
        const std::uint32_t word_count = words[index] >> 16U;
        const auto word = [&](std::size_t place) { return words[index + place]; };
        if (opcode == 248U) // OpLabel
            block = &blocks[word(1)];
        else if (opcode == 249U) // OpBranch
            block->next = {word(1)};
        else if (opcode == 250U) // OpBranchConditional
            block->next = {word(2), word(3)};
        else if (opcode == 251U) // OpSwitch with 32-bit cases
        {
            block->next = {word(2)};
            for (std::uint32_t place = 4; place < word_count; place += 2)
                block->next.push_back(word(place));
        }
        else if (opcode == 57U) // OpFunctionCall
            calls = true;
        else if (opcode == 5380U) // OpDemoteToHelperInvocation
            block->discards = true;
        else if (opcode >= 333U && opcode <= 366U) // OpGroupNonUniform*
        {
            block->wave = true;
            block->wave_after_discard |= block->discards;
        }
    }
    for (const auto& [label, start] : blocks)
    {
        if (!start.discards)
            continue;
        std::set<std::uint32_t> seen;
        std::vector<std::uint32_t> open = start.next;
        bool found = start.wave_after_discard || calls;
        while (!open.empty() && !found)
        {
            const std::uint32_t next = open.back();
            open.pop_back();
            if (!seen.insert(next).second)
                continue;
            found = blocks[next].wave;
            open.insert(open.end(), blocks[next].next.begin(), blocks[next].next.end());
        }
        if (found)
            return true;
    }
    return false;
}

// Texture reads that take a texture or a sampler from a table at an index that is no
// constant, and do not have the decoration for one that differs between the pixels of a
// thread. Without it, a GPU may read all of them from the texture of one pixel.
std::size_t reads_without_nonuniform(std::span<const std::byte> spirv)
{
    std::vector<std::uint32_t> words(spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), words.size() * sizeof(std::uint32_t));
    std::set<std::uint32_t> resource_pointer_types;
    std::set<std::uint32_t> constants;
    std::set<std::uint32_t> nonuniform;
    // Pointers to such an element of a table, and what was loaded from them.
    std::set<std::uint32_t> elements;
    std::size_t missing = 0;
    for (std::size_t index = 5; index < words.size() && words[index] >> 16U != 0;
         index += words[index] >> 16U)
    {
        constexpr std::uint32_t OpTypePointer = 32;
        constexpr std::uint32_t OpConstant = 43;
        constexpr std::uint32_t OpLoad = 61;
        constexpr std::uint32_t OpAccessChain = 65;
        constexpr std::uint32_t OpDecorate = 71;
        constexpr std::uint32_t OpSampledImage = 86;
        constexpr std::uint32_t OpImageFetch = 95;
        constexpr std::uint32_t OpImageQuerySizeLod = 103;
        constexpr std::uint32_t StorageClassUniformConstant = 0;
        constexpr std::uint32_t DecorationNonUniform = 5300;
        const std::span<const std::uint32_t> instruction = std::span(words).subspan(
            index, std::min<std::size_t>(words[index] >> 16U, words.size() - index));
        switch (instruction[0] & 0xffffU)
        {
        case OpDecorate:
            if (instruction[2] == DecorationNonUniform)
                nonuniform.insert(instruction[1]);
            break;
        case OpTypePointer:
            if (instruction[2] == StorageClassUniformConstant)
                resource_pointer_types.insert(instruction[1]);
            break;
        case OpConstant:
            constants.insert(instruction[2]);
            break;
        case OpAccessChain:
            if (resource_pointer_types.contains(instruction[1]) &&
                !constants.contains(instruction[4]))
                elements.insert(instruction[2]);
            break;
        case OpLoad:
            if (elements.contains(instruction[3]))
                elements.insert(instruction[2]);
            break;
        case OpSampledImage:
            missing += (elements.contains(instruction[3]) || elements.contains(instruction[4])) &&
                !nonuniform.contains(instruction[2]);
            break;
        case OpImageFetch:
        case OpImageQuerySizeLod:
            missing += elements.contains(instruction[3]) && !nonuniform.contains(instruction[3]);
            break;
        }
    }
    return missing;
}

bool has_dont_flatten_selection(std::span<const std::byte> spirv)
{
    if (spirv.size() % sizeof(std::uint32_t) != 0)
        return false;
    std::vector<std::uint32_t> words(
        spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), spirv.size());
    for (std::size_t index = 5; index < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[index] >> 16U);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[index] & 0xffffU);
        if (word_count == 0 || index + word_count > words.size())
            return false;
        constexpr std::uint16_t OpSelectionMerge = 247;
        constexpr std::uint32_t SelectionControlDontFlatten = 2U;
        if (opcode == OpSelectionMerge && word_count >= 3 &&
            (words[index + 2] & SelectionControlDontFlatten) != 0)
        {
            return true;
        }
        index += word_count;
    }
    return false;
}

struct FilesystemShaderVfs
{
    static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
    {
        const auto& root = *static_cast<const std::filesystem::path*>(context);
        std::ifstream input(root / std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!input)
            return false;
        const std::streamsize size = input.tellg();
        if (size < 0)
            return false;
        input.seekg(0);
        bytes.resize(static_cast<std::size_t>(size));
        return size == 0 || input.read(reinterpret_cast<char*>(bytes.data()), size).good();
    }
};

struct MemoryShaderVfs
{
    static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
    {
        auto& self = *static_cast<MemoryShaderVfs*>(context);
        self.requests.emplace_back(path);
        const auto found = self.files.find(std::string(path));
        if (found == self.files.end())
            return false;
        bytes.assign(reinterpret_cast<const std::byte*>(found->second.data()),
                     reinterpret_cast<const std::byte*>(found->second.data() + found->second.size()));
        return true;
    }

    std::unordered_map<std::string, std::string> files;
    std::vector<std::string> requests;
};

bool load_document(std::filesystem::path& root, std::string_view path,
                   R5RenderGraphSourceDocument& document)
{
    std::vector<std::byte> bytes;
    if (!FilesystemShaderVfs::read(&root, path, bytes))
        return false;
    document.path = path;
    document.contents.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return true;
}

const R5RenderGraphShaderArtifact* artifact_for(
    std::span<const R5RenderGraphShaderArtifact> artifacts, std::string_view node_id)
{
    const auto found = std::ranges::find(artifacts, node_id, &R5RenderGraphShaderArtifact::node_id);
    return found == artifacts.end() ? nullptr : &*found;
}

const R5SpirvMetadata* stage_for(const R5RenderGraphShaderArtifact& artifact, R5ShaderStage stage)
{
    const auto found = std::ranges::find(artifact.stages, stage,
                                         &R5RenderGraphShaderStageArtifact::stage);
    return found == artifact.stages.end() ? nullptr : &found->metadata;
}

struct StructMember
{
    std::string_view name;
    std::size_t offset = 0;
    bool operator==(const StructMember&) const = default;
};

// The members of a struct in a shader. The views refer to its words. The
// compiler gives local variables a type of the same name without offsets.
std::vector<StructMember> struct_members(
    std::span<const std::uint32_t> words, std::string_view name)
{
    constexpr std::uint32_t OpName = 5, OpMemberName = 6, OpMemberDecorate = 72;
    constexpr std::uint32_t DecorationOffset = 35;
    const auto text = [&words](std::size_t word) {
        return std::string_view(reinterpret_cast<const char*>(&words[word]));
    };
    std::map<std::uint32_t, std::vector<StructMember>> structs;
    std::vector<std::uint32_t> found;
    for (std::size_t word = 5; word < words.size() && words[word] >> 16 != 0;
         word += words[word] >> 16)
    {
        const std::uint32_t opcode = words[word] & 0xffffU;
        if (opcode == OpName && text(word + 2) == name)
            found.push_back(words[word + 1]);
        const bool offset = opcode == OpMemberDecorate && words[word + 3] == DecorationOffset;
        if (opcode != OpMemberName && !offset)
            continue;
        auto& members = structs[words[word + 1]];
        members.resize(std::max<std::size_t>(members.size(), words[word + 2] + 1));
        if (offset)
            members[words[word + 2]].offset = words[word + 4];
        else
            members[words[word + 2]].name = text(word + 3);
    }
    for (const std::uint32_t id : found)
    {
        if (!structs[id].empty() && structs[id].back().offset != 0)
            return structs[id];
    }
    return {};
}

// The size of R5GpuFrameData does not show members in a different order.
bool frame_data_has_the_layout_of_the_shaders(
    const R5RenderGraphShaderStageArtifact& stage)
{
    static constexpr auto FrameDataMembers = std::to_array<StructMember>({
        {"viewProjection", offsetof(R5GpuFrameData, view_projection)},
        {"inverseViewProjection", offsetof(R5GpuFrameData, inverse_view_projection)},
        {"previousViewProjection", offsetof(R5GpuFrameData, previous_view_projection)},
        {"hudViewProjection", offsetof(R5GpuFrameData, hud_view_projection)},
        {"cameraHudViewProjection", offsetof(R5GpuFrameData, camera_hud_view_projection)},
        {"inverseHudViewProjection", offsetof(R5GpuFrameData, inverse_hud_view_projection)},
        {"inverseCameraHudViewProjection", offsetof(R5GpuFrameData, inverse_camera_hud_view_projection)},
        {"cameraPosition", offsetof(R5GpuFrameData, camera_position)},
        {"resolutionAndInvResolution", offsetof(R5GpuFrameData, resolution_and_inverse)},
        {"timeAndFrame", offsetof(R5GpuFrameData, time_and_frame)},
        {"fogParameters", offsetof(R5GpuFrameData, fog_parameters)},
        {"fogColor", offsetof(R5GpuFrameData, fog_color)},
        {"windDirectionAndStrength", offsetof(R5GpuFrameData, wind_direction_and_strength)},
        {"vegetationWave", offsetof(R5GpuFrameData, vegetation_wave)},
        {"environmentAmbient", offsetof(R5GpuFrameData, environment_ambient)},
        {"environmentHemi", offsetof(R5GpuFrameData, environment_hemi)},
        {"sunColor", offsetof(R5GpuFrameData, sun_color)},
        {"sunDirection", offsetof(R5GpuFrameData, sun_direction)},
        {"skyColorAndWeight", offsetof(R5GpuFrameData, sky_color_and_weight)},
        {"skyRotationAndPadding", offsetof(R5GpuFrameData, sky_rotation_and_padding)},
        {"cloudsColor", offsetof(R5GpuFrameData, clouds_color)},
        {"rainColorAndDensity", offsetof(R5GpuFrameData, rain_color_and_density)},
        {"weatherWind", offsetof(R5GpuFrameData, weather_wind)},
        {"rainViewProjection", offsetof(R5GpuFrameData, rain_view_projection)},
        {"inverseRainViewProjection", offsetof(R5GpuFrameData, inverse_rain_view_projection)},
        {"wetCells", offsetof(R5GpuFrameData, wet_cells)},
        {"rainDirectionAndBias", offsetof(R5GpuFrameData, rain_direction_and_bias)},
        {"rainSimulation", offsetof(R5GpuFrameData, rain_simulation)},
        {"displayParameters", offsetof(R5GpuFrameData, display_parameters)},
        {"rendererSettings0", offsetof(R5GpuFrameData, renderer_settings0)},
        {"rendererSettings1", offsetof(R5GpuFrameData, renderer_settings1)},
        {"forwardAmbientAndWater", offsetof(R5GpuFrameData, forward_ambient_and_water)},
        {"forwardHemi", offsetof(R5GpuFrameData, forward_hemi)},
        {"forwardSun", offsetof(R5GpuFrameData, forward_sun)},
        {"sunDisc", offsetof(R5GpuFrameData, sun_disc)},
        {"sunDiscColor", offsetof(R5GpuFrameData, sun_disc_color)},
        {"effectColor", offsetof(R5GpuFrameData, effect_color)},
        {"effectGray", offsetof(R5GpuFrameData, effect_gray)},
        {"effectAdd", offsetof(R5GpuFrameData, effect_add)},
        {"effectShift", offsetof(R5GpuFrameData, effect_shift)},
        {"effectNoise", offsetof(R5GpuFrameData, effect_noise)},
        {"imageCorrections", offsetof(R5GpuFrameData, image_corrections)},
        {"colorGrading", offsetof(R5GpuFrameData, color_grading)},
        {"vignette", offsetof(R5GpuFrameData, vignette)},
        {"filmCurve0", offsetof(R5GpuFrameData, film_curve)},
        {"filmCurve1", offsetof(R5GpuFrameData, film_curve) + 16},
        {"filmGammaAndBloom", offsetof(R5GpuFrameData, film_gamma_and_bloom)},
        {"bloomWeights", offsetof(R5GpuFrameData, bloom_weights)},
        {"pdaScreen", offsetof(R5GpuFrameData, pda_screen)},
        {"sunShafts", offsetof(R5GpuFrameData, sun_shafts)},
        {"wetViewProjection", offsetof(R5GpuFrameData, wet_view_projection)},
        {"wetSurfaces", offsetof(R5GpuFrameData, wet_surfaces)},
        {"visor", offsetof(R5GpuFrameData, visor)},
        {"depthOfField", offsetof(R5GpuFrameData, depth_of_field)},
        {"distortionArea", offsetof(R5GpuFrameData, distortion_area)},
    });
    std::vector<std::uint32_t> words(stage.spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), stage.spirv.data(), words.size() * sizeof(std::uint32_t));
    const std::vector<StructMember> members = struct_members(words, "R5FrameData");
    if (std::ranges::equal(members, FrameDataMembers))
        return true;
    const auto [shader, engine] = std::ranges::mismatch(members, FrameDataMembers);
    std::cerr << "R5FrameData differs from R5GpuFrameData at "
              << (shader == members.end() ? "the end" : shader->name) << '\n';
    return false;
}

bool descriptor_matches(const R5SpirvMetadata& metadata, std::string_view name,
                        std::uint32_t descriptor_set, std::uint32_t array_count)
{
    return std::ranges::any_of(metadata.descriptors, [&](const auto& descriptor) {
        return descriptor.name == name && descriptor.descriptor_set == descriptor_set &&
               descriptor.array_count == array_count;
    });
}

// A missing effect texture turns its effect off without an error, so every
// environment image of the graph must have a known origin.
bool loads_every_environment_image(const R5RenderGraphDescription& description)
{
    // The weather, the sun, the level, or the game selects these files.
    std::set<std::string_view> loaded = {
        "builtin.environment.sky0", "builtin.environment.sky1",
        "builtin.environment.cloud0", "builtin.environment.cloud1",
        "builtin.environment.environment0", "builtin.environment.environment1",
        "builtin.environment.materialCurves", "builtin.environment.sunDisc",
        "builtin.environment.reflectionWeapon", "builtin.environment.reflectionWindow",
        "builtin.environment.reflectionCone",
        "builtin.environment.colorMap0", "builtin.environment.colorMap1",
        "builtin.environment.visorCracks"};
    R5GameplayEnvironmentImages images;
    for (const auto& image : R5FixedEnvironmentImages)
    {
        if (!expect(loaded.insert(image.source).second && !image.texture.empty() &&
                    (images.*image.member).owner == 0U,
                "each fixed environment image must have its own source, file and handle"))
            return false;
        (images.*image.member).owner = 1U;
    }
    std::set<std::string_view> read;
    for (const R5RenderGraphNode& node : description.nodes)
        for (const R5RenderGraphInput& input : node.inputs)
            if (input.source.starts_with("builtin.environment."))
                read.insert(input.source);
    for (const std::string_view source : read)
        if (!loaded.contains(source))
            std::cerr << source << " is never loaded\n";
    for (const std::string_view source : loaded)
        if (!read.contains(source))
            std::cerr << source << " is never read\n";
    return expect(read == loaded,
        "the renderer must load every environment image that the graph reads");
}

bool compiles_json_driven_gameplay_abi_matrix()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphSourceDocument root_document;
    if (!expect(load_document(root, "r5/rendergraphs/validation/gameplay_abi.json", root_document),
                "the gameplay ABI validation root must be readable"))
    {
        return false;
    }

    R5RenderGraphDescription root_description;
    std::string diagnostics;
    if (!expect(parse_r5_render_graph_root(root_document, root_description, diagnostics),
                "the gameplay ABI validation root must parse"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    std::vector<R5RenderGraphSourceDocument> node_documents;
    for (const std::string& path : root_description.node_files)
    {
        R5RenderGraphSourceDocument document;
        if (!expect(load_document(root, path, document),
                    "every gameplay ABI node document must be readable"))
        {
            return false;
        }
        node_documents.push_back(std::move(document));
    }

    R5RenderGraphDescription description;
    if (!expect(parse_r5_render_graph(root_document, node_documents, description, diagnostics),
                "the modular gameplay ABI validation graph must parse"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    if (!loads_every_environment_image(description))
        return false;

    const std::vector<R5RenderGraphBuiltin> builtins = {
        {"builtin.draw_stream.ui", "draw_stream<ui>"},
        {"builtin.draw_stream.captured_ui", "draw_stream<ui>"},
        {"builtin.draw_stream.wallmarks", "draw_stream<ordered>"},
        {"builtin.draw_stream.water", "draw_stream<ordered>"},
        {"builtin.draw_stream.transparent", "draw_stream<ordered>"},
        {"builtin.draw_stream.distortion", "draw_stream<ordered>"},
        {"builtin.draw_stream.flares", "draw_stream<ordered>"},
        {"builtin.draw.procedural", "draw<procedural>"},
        {"builtin.dispatch.compute", "dispatch<compute>"},
        {"builtin.frame.data", "storage_buffer<R5FrameData>"},
        {"builtin.frame.sunShadowData", "storage_buffer<R5SunShadowData>"},
        {"builtin.frame.drawCount", "uint"},
        {"builtin.frame.viewIndex", "uint"},
        {"builtin.frame.rainViewIndex", "uint"},
        {"builtin.frame.sunCascade0ViewIndex", "uint"},
        {"builtin.frame.sunCascade1ViewIndex", "uint"},
        {"builtin.frame.sunCascade2ViewIndex", "uint"},
        {"builtin.frame.gamma", "float"},
        {"builtin.frame.brightness", "float"},
        {"builtin.frame.contrast", "float"},
        {"builtin.frame.wetViewIndex", "uint"},
        {"builtin.environment.cloud0", "texture2d<environment>"},
        {"builtin.environment.cloud1", "texture2d<environment>"},
        {"builtin.environment.sky0", "texture_cube<environment>"},
        {"builtin.environment.sky1", "texture_cube<environment>"},
        {"builtin.environment.environment0", "texture_cube<environment>"},
        {"builtin.environment.environment1", "texture_cube<environment>"},
        {"builtin.environment.materialCurves", "texture3d<environment>"},
        {"builtin.environment.rain", "texture2d<environment>"},
        {"builtin.environment.rainSplash", "texture2d<environment>"},
        {"builtin.environment.waterNormal", "texture2d<environment>"},
        {"builtin.environment.waterDistortion", "texture2d<environment>"},
        {"builtin.environment.waterFoam", "texture2d<environment>"},
        {"builtin.environment.sunDisc", "texture2d<environment>"},
        {"builtin.environment.reflectionWeapon", "texture_cube<environment>"},
        {"builtin.environment.reflectionWindow", "texture_cube<environment>"},
        {"builtin.environment.reflectionCone", "texture_cube<environment>"},
        {"builtin.environment.smaaArea", "texture2d<environment>"},
        {"builtin.environment.smaaSearch", "texture2d<environment>"},
        {"builtin.environment.noise", "texture2d<environment>"},
        {"builtin.environment.waterFlow", "texture2d<environment>"},
        {"builtin.environment.waterSplashes", "texture2d_array<environment>"},
        {"builtin.environment.colorMap0", "texture2d<environment>"},
        {"builtin.environment.colorMap1", "texture2d<environment>"},
        {"builtin.environment.visorCracks", "texture2d<environment>"},
        {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
        {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
        {"builtin.scene.boxes", "storage_buffer<R5DrawBox>"},
        {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
        {"builtin.scene.grassBlades", "storage_buffer<R5GrassBlade>"},
        {"builtin.scene.grassBatches", "storage_buffer<R5GrassBatch>"},
        {"builtin.scene.grassRuns", "storage_buffer<R5GrassRun>"},
        {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
        {"builtin.scene.localShadows", "storage_buffer<R5LocalShadowRecord>"},
        {"builtin.scene.materialSamplers", "sampler_array<16>"},
        {"builtin.scene.materialTextures", "sampled_image_array"},
        {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
        {"builtin.scene.skinBatches", "storage_buffer<R5SkinBatch>"},
        {"builtin.scene.skinnedVertices", "storage_buffer<R5CanonicalVertex>"},
        {"builtin.scene.skins", "storage_buffer<R5SkinMatrix>"},
    };
    R5CompiledRenderGraph compiled;
    if (!expect(compile_r5_render_graph(description, builtins, compiled, diagnostics),
                "the typed gameplay ABI graph must dependency-compile") ||
        !expect(compiled.nodes.size() == 73U,
                "the validation outputs must keep every representative family live"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    std::vector<R5RenderGraphShaderContract> contracts;
    contracts.reserve(compiled.nodes.size());
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        if (!node.program)
            continue;
        contracts.emplace_back();
        if (!expect(build_r5_render_graph_shader_contract(
                        node, contracts.back(),
                        diagnostics),
                    "every programmed gameplay node must generate a shader contract"))
        {
            std::cerr << diagnostics << '\n';
            return false;
        }
    }
    if (!expect(link_r5_render_graph_shader_contracts(contracts, diagnostics),
                "the JSON gameplay nodes must link one shared physical ABI"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    R5RenderGraphShaderCompiler compiler(FilesystemShaderVfs::read, &root);
    std::vector<R5RenderGraphShaderArtifact> artifacts;
    std::size_t stage_count = 0U;
    std::size_t contract_index = 0;
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
    {
        const R5RenderGraphNode& node =
            description.nodes[compiled_node.description_index];
        if (!node.program)
            continue;
        artifacts.emplace_back();
        if (!expect(compiler.compile(node, contracts[contract_index++],
                                     artifacts.back(), diagnostics),
                    "every linked JSON gameplay shader must compile and reflect"))
        {
            std::cerr << diagnostics << '\n';
            return false;
        }
        stage_count += artifacts.back().stages.size();
        if (node.id == "gameplay_fullscreen" &&
            !expect(frame_data_has_the_layout_of_the_shaders(artifacts.back().stages.back()),
                "the engine and the shaders must agree on each member of the frame data"))
        {
            return false;
        }
    }
    std::size_t unmarked_reads = 0;
    for (const R5RenderGraphShaderArtifact& artifact : artifacts)
    {
        for (const R5RenderGraphShaderStageArtifact& stage : artifact.stages)
        {
            const std::size_t missing = reads_without_nonuniform(stage.spirv);
            unmarked_reads += missing;
            if (missing != 0)
                std::cerr << artifact.node_id << ' ' << stage.entry_point << ": " << missing << '\n';
        }
    }
    if (!expect(unmarked_reads == 0,
            "NonUniformResourceIndex works only directly inside the brackets of the table"))
    {
        return false;
    }
    // A driver keeps every output of a pipeline without a pixel shader, and the work for it.
    std::size_t depth_only_count = 0U;
    for (const R5RenderGraphShaderArtifact& artifact : artifacts)
    {
        if (artifact.stages.size() != 1U || artifact.stages[0].stage != R5ShaderStage::Vertex)
            continue;
        ++depth_only_count;
        if (!expect(std::ranges::none_of(artifact.stages[0].metadata.interface_variables,
                        [](const R5SpirvInterfaceVariable& variable) {
                            return variable.storage_class == R5SpirvStorageClass::Output; }),
                "a vertex shader without a pixel shader must write only the position"))
        {
            std::cerr << artifact.node_id << '\n';
            return false;
        }
    }
    if (!expect(depth_only_count == 7U,
                "near solids, the lamps, the level of their maps with its clear, and three sun cascades need no pixel shader"))
    {
        return false;
    }
    if (!expect(stage_count == 104U,
                "the JSON matrix must compile all of its compute and graphics programs"))
    {
        return false;
    }

    R5RenderGraphLayoutPlan layout;
    if (!expect(build_r5_render_graph_layout_plan(contracts, artifacts, layout, diagnostics),
                "the reflected gameplay matrix must lower to set 0/1/2 layouts"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    const auto* rigid = artifact_for(artifacts, "gameplay_rigid");
    const auto* skinning = artifact_for(artifacts, "gameplay_skinning");
    const auto* cull = artifact_for(artifacts, "gameplay_cull");
    const auto* sun_cull = artifact_for(artifacts, "gameplay_sun_cull0");
    const auto* lighting = artifact_for(artifacts, "gameplay_lighting");
    const auto* clouds = artifact_for(artifacts, "gameplay_clouds");
    const auto* rain = artifact_for(artifacts, "gameplay_rain_streaks");
    const auto* rain_splashes = artifact_for(artifacts, "gameplay_rain_splashes");
    const auto* fullscreen = artifact_for(artifacts, "gameplay_fullscreen");
    if (!expect(rigid && skinning && cull && sun_cull && lighting && clouds &&
                    rain && rain_splashes && fullscreen,
                "every representative artifact must be retained"))
    {
        return false;
    }
    const auto* rigid_vertex = stage_for(*rigid, R5ShaderStage::Vertex);
    const auto rigid_vertex_artifact = std::ranges::find(
        rigid->stages, R5ShaderStage::Vertex,
        &R5RenderGraphShaderStageArtifact::stage);
    if (!expect(rigid_vertex_artifact != rigid->stages.end() &&
                    !has_overaligned_load(
                        rigid_vertex_artifact->spirv, 4U),
            "physical geometry loads must retain conservative 4-byte alignment"))
    {
        return false;
    }
    if (!expect(has_dont_flatten_selection(
                    rigid_vertex_artifact->spirv),
            "static BDA and dynamic descriptor loads must remain in distinct control-flow branches"))
    {
        return false;
    }
    constexpr std::uint32_t BuiltInInstanceIndex = 43U;
    constexpr std::uint32_t BuiltInDrawIndex = 4426U;
    if (!expect(has_builtin(rigid_vertex_artifact->spirv,
                    BuiltInInstanceIndex) &&
                    !has_builtin(rigid_vertex_artifact->spirv,
                        BuiltInDrawIndex),
            "indirect geometry must index compacted draws through firstInstance"))
    {
        return false;
    }
    // The near leaves are drawn twice, and the second pass takes only equal depths. So
    // both must run the same vertex shader, and a driver may not change its results.
    const auto* leaf_depth = artifact_for(artifacts, "gameplay_near_leaf_depth");
    const auto* leaves = artifact_for(artifacts, "gameplay_near_leaves");
    if (!expect(leaf_depth && leaves &&
                    leaf_depth->stages[0].spirv == leaves->stages[0].spirv &&
                    has_invariant_position(leaves->stages[0].spirv),
            "both passes of the near leaves must give the same positions"))
    {
        return false;
    }
    // Near solids also have two passes, and the first one only needs the position.
    const auto* solid_depth = artifact_for(artifacts, "gameplay_near_solid_depth");
    if (!expect(solid_depth && solid_depth->stages.size() == 1 &&
                    has_invariant_position(solid_depth->stages[0].spirv) &&
                    has_invariant_position(rigid_vertex_artifact->spirv),
            "both passes of the near solids must give the same positions"))
    {
        return false;
    }
    for (const R5RenderGraphShaderArtifact& artifact : artifacts)
    {
        for (const R5RenderGraphShaderStageArtifact& stage : artifact.stages)
        {
            if (!expect(stage.stage != R5ShaderStage::Fragment || !waves_follow_discard(stage.spirv),
                    "a pixel must not reach a wave operation after a discard"))
            {
                std::cerr << artifact.node_id << '\n';
                return false;
            }
        }
    }
    // With a discard in the shader, the GPU can write the depth only after it.
    const auto* far_leaves = artifact_for(artifacts, "gameplay_far_leaves");
    if (!expect(far_leaves && rigid->stages.size() == 2 && far_leaves->stages.size() == 2 &&
                    !can_discard(rigid->stages[1].spirv) && can_discard(far_leaves->stages[1].spirv),
            "only surfaces with an alpha test may discard pixels"))
    {
        return false;
    }
    const auto* rigid_fragment = stage_for(*rigid, R5ShaderStage::Fragment);
    const auto* skinning_compute = stage_for(*skinning, R5ShaderStage::Compute);
    const auto* cull_compute = stage_for(*cull, R5ShaderStage::Compute);
    const auto* sun_cull_compute = stage_for(*sun_cull, R5ShaderStage::Compute);
    const auto* lighting_fragment = stage_for(*lighting, R5ShaderStage::Fragment);
    const auto* clouds_fragment = stage_for(*clouds, R5ShaderStage::Fragment);
    const auto* rain_fragment = stage_for(*rain, R5ShaderStage::Fragment);
    const auto* rain_splash_vertex =
        stage_for(*rain_splashes, R5ShaderStage::Vertex);
    const auto* rain_splash_fragment =
        stage_for(*rain_splashes, R5ShaderStage::Fragment);
    const auto* fullscreen_fragment = stage_for(*fullscreen, R5ShaderStage::Fragment);
    R5RenderGraphResourcePlan resources;
    if (!expect(build_r5_render_graph_resource_plan(
                    description, compiled, layout, resources, diagnostics),
                "the gameplay ABI must lower named images and buffers"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto indirect = std::ranges::find(resources.buffers,
        std::string_view("gameplay_cull.indirectDraws"),
        &R5RenderGraphBufferResourcePlan::source);
    const auto indirect_count = std::ranges::find(resources.buffers,
        std::string_view("gameplay_cull.visibleDrawCount"),
        &R5RenderGraphBufferResourcePlan::source);
    const auto depth = std::ranges::find(resources.images,
        std::string_view("gameplay_near_solid_depth.depth"), &R5RenderGraphImageResourcePlan::source);
    const auto rain_depth = std::ranges::find(resources.images,
        std::string_view("gameplay_rain_occlusion.depth"),
        &R5RenderGraphImageResourcePlan::source);
    const auto rain_drops = std::ranges::find(resources.buffers,
        std::string_view("gameplay_rain_simulate.drops"),
        &R5RenderGraphBufferResourcePlan::source);
    const auto visible_rain_drops = std::ranges::find(resources.buffers,
        std::string_view("gameplay_rain_streak_cull.visibleDropIndices"),
        &R5RenderGraphBufferResourcePlan::source);
    R5RenderGraphRenderingPlan rendering;
    if (!expect(build_r5_render_graph_rendering_plan(description, compiled,
                    resources, artifacts, rendering, diagnostics),
                "the gameplay ABI must lower compute and indirect graphics work"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    R5RenderGraphSynchronizationPlan synchronization;
    if (!expect(build_r5_render_graph_synchronization_plan(description,
                    compiled, resources, synchronization, diagnostics),
                "the gameplay ABI must lower image and buffer hazards"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto rain_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_rain_streaks"), &R5RenderGraphGraphicsNodePlan::node_id);
    const auto rain_splash_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_rain_splashes"), &R5RenderGraphGraphicsNodePlan::node_id);
    const auto rigid_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_rigid"), &R5RenderGraphGraphicsNodePlan::node_id);
    const auto near_solid_depth_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_near_solid_depth"), &R5RenderGraphGraphicsNodePlan::node_id);
    const auto near_leaf_depth_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_near_leaf_depth"), &R5RenderGraphGraphicsNodePlan::node_id);
    const auto near_leaves_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_near_leaves"), &R5RenderGraphGraphicsNodePlan::node_id);
    const auto transparent_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_transparent"), &R5RenderGraphGraphicsNodePlan::node_id);
    const auto node_order = [&compiled](const char* node_id) {
        return std::ranges::find(compiled.nodes, node_id,
                   &R5CompiledRenderGraphNode::id) - compiled.nodes.begin();
    };
    // Memory is shared outside these ranges, so a use they miss corrupts the frame.
    if (!expect(depth->first_node == node_order("gameplay_near_solid_depth") &&
                    depth->last_node == node_order("gameplay_fullscreen") &&
                    indirect->first_node == node_order("gameplay_cull") &&
                    indirect->last_node == node_order("gameplay_rigid"),
            "resource lifetimes must reach from the producer to the last consumer"))
    {
        return false;
    }
    const auto opaque_sun_node = std::ranges::find(rendering.nodes,
        std::string_view("gameplay_sun_shadow_opaque0"),
        &R5RenderGraphGraphicsNodePlan::node_id);
    const auto rain_compute = std::ranges::find(rendering.compute_nodes,
        std::string_view("gameplay_rain_simulate"), &R5RenderGraphComputeNodePlan::node_id);
    const auto rain_prepare = std::ranges::find(rendering.compute_nodes,
        std::string_view("gameplay_rain_streak_prepare"), &R5RenderGraphComputeNodePlan::node_id);
    const auto rain_streak_cull = std::ranges::find(rendering.compute_nodes,
        std::string_view("gameplay_rain_streak_cull"), &R5RenderGraphComputeNodePlan::node_id);
    const auto find_buffer_barrier = [&synchronization](
                                         const char* node_id, const char* source)
        -> const R5RenderGraphBufferBarrierPlan* {
        const auto node = std::ranges::find(synchronization.nodes, node_id,
            &R5RenderGraphNodeSynchronizationPlan::node_id);
        if (node == synchronization.nodes.end())
            return nullptr;
        const auto barrier = std::ranges::find(node->buffer_barriers, source,
            &R5RenderGraphBufferBarrierPlan::source);
        return barrier == node->buffer_barriers.end() ? nullptr : &*barrier;
    };
    const auto cull_command_barrier = find_buffer_barrier(
        "gameplay_rain_streak_cull",
        "gameplay_rain_streak_prepare.streakCommands");
    const auto draw_command_barrier = find_buffer_barrier(
        "gameplay_rain_streaks",
        "gameplay_rain_streak_prepare.streakCommands");
    const auto visible_index_barrier = find_buffer_barrier(
        "gameplay_rain_streaks",
        "gameplay_rain_streak_cull.visibleDropIndices");
    // The shaders of these passes read the skinned vertices through an address, which
    // no reflection shows. So each of them must say it.
    std::size_t skinned_writes = 0;
    std::size_t skinned_reads = 0;
    bool skinned_order = true;
    for (const auto& node : description.nodes)
    {
        const bool pulls_vertices = node.kind == R5RenderGraphNodeKind::Graphics &&
            std::ranges::any_of(node.inputs, [](const auto& input) {
                return input.type == "storage_buffer<R5DrawRecord>"; });
        const bool reads_skinned = std::ranges::any_of(node.inputs, [](const auto& input) {
            return input.source == "builtin.scene.skinnedVertices"; });
        // Nothing that moves stops the rain, and marks, water and flares are no models.
        const bool without_models = node.id == "gameplay_rain_occlusion" ||
            node.id == "gameplay_wet_occlusion" || node.id == "gameplay_wallmarks" ||
            node.id == "gameplay_water" || node.id == "gameplay_flares";
        if (node.id != "gameplay_skinning")
        {
            skinned_order = skinned_order &&
                reads_skinned == (pulls_vertices && !without_models) && (!reads_skinned ||
                    node_order(node.id.c_str()) > node_order("gameplay_skinning"));
        }
        const auto* barrier =
            find_buffer_barrier(node.id.c_str(), "builtin.scene.skinnedVertices");
        if (!barrier)
            continue;
        skinned_writes += barrier->destination_access_mask ==
            (VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        skinned_reads +=
            barrier->source_stage_mask == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
            (barrier->source_access_mask & VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT) != 0 &&
            barrier->destination_stage_mask == VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT &&
            barrier->destination_access_mask == VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    }
    if (!expect(skinned_order && skinned_writes == 1U && skinned_reads == 1U,
            "all passes with models must wait for the skinning"))
    {
        return false;
    }
    return expect(resources.images.size() == 47U &&
                      depth != resources.images.end() &&
                      depth->format == R5RenderGraphImageFormat::D32Float &&
                      (depth->usage & R5RenderGraphImageDepthAttachment) != 0,
                  "the gameplay graph must plan its G-buffer, lighting, and final images") &&
           expect(resources.buffers.size() == 89U,
                  "the gameplay graph must retain scene and persistent rain buffers") &&
           expect(rain_depth != resources.images.end() &&
                      rain_depth->extent == R5RenderGraphExtent2D{512U, 512U} &&
                      rain_drops != resources.buffers.end() &&
                      rain_drops->lifetime ==
                          R5RenderGraphBufferLifetime::Persistent &&
                      rain_drops->element_capacity == 2500U &&
                      visible_rain_drops != resources.buffers.end() &&
                      visible_rain_drops->lifetime ==
                          R5RenderGraphBufferLifetime::Transient &&
                      visible_rain_drops->element_size == sizeof(std::uint32_t) &&
                      visible_rain_drops->element_capacity == 2500U,
                  "rain must retain a fixed occlusion map and persistent drop state") &&
           expect(indirect != resources.buffers.end() &&
                      indirect->element_size == 20U &&
                      (indirect->usage & R5RenderGraphBufferIndirect) != 0,
                  "the cull output must become a stream of indexed indirect draws") &&
           expect(indirect_count != resources.buffers.end() &&
                      indirect_count->element_size == 4U &&
                      indirect_count->element_capacity == 1U &&
                      (indirect_count->usage &
                          R5RenderGraphBufferIndirect) != 0 &&
                      (indirect_count->usage &
                          R5RenderGraphBufferTransferDestination) != 0,
                  "the cull output must expose one clearable indirect count") &&
           expect(resources.buffer_descriptors.size() == 157U,
                  "all producer and consumer storage-buffer descriptors must be planned") &&
           expect(rendering.compute_nodes.size() == 31U &&
                      rain_compute != rendering.compute_nodes.end() &&
                      rain_compute->element_count == 2500U &&
                      rain_prepare != rendering.compute_nodes.end() &&
                      rain_prepare->element_count == 1U &&
                      rain_streak_cull != rendering.compute_nodes.end() &&
                      rain_streak_cull->element_count == 2500U &&
                      rendering.nodes.size() == 42U &&
                      rigid_node != rendering.nodes.end() &&
                      rigid_node->operation ==
                          R5RenderGraphGraphicsOperation::DrawIndexedIndirect &&
                      rigid_node->work_source ==
                          "gameplay_cull.indirectDraws" &&
                      rigid_node->work_count_source ==
                          "gameplay_cull.visibleDrawCount" &&
                      rigid_node->depth_test_enable &&
                      rigid_node->depth_write_enable &&
                      rigid_node->depth_attachment &&
                      rigid_node->depth_attachment->format ==
                          R5RenderGraphImageFormat::D32Float &&
                      // Cheap depth first, and then only what is visible.
                      near_solid_depth_node != rendering.nodes.end() &&
                      near_solid_depth_node->color_attachments.empty() &&
                      near_solid_depth_node->depth_write_enable &&
                      rigid_node->depth_compare_operation == VK_COMPARE_OP_LESS_OR_EQUAL &&
                      node_order("gameplay_near_solid_depth") < node_order("gameplay_rigid") &&
                      near_leaf_depth_node != rendering.nodes.end() &&
                      near_leaf_depth_node->color_attachments.empty() &&
                      near_leaf_depth_node->depth_write_enable &&
                      near_leaves_node != rendering.nodes.end() &&
                      near_leaves_node->depth_test_enable &&
                      near_leaves_node->depth_compare_operation == VK_COMPARE_OP_EQUAL &&
                      !near_leaves_node->depth_write_enable &&
                      near_leaves_node->work_source == near_leaf_depth_node->work_source &&
                      node_order("gameplay_rigid") < node_order("gameplay_farthest_depths") &&
                      node_order("gameplay_farthest_depths") < node_order("gameplay_cull_rest") &&
                      node_order("gameplay_rigid_rest") < node_order("gameplay_near_leaf_depth") &&
                      node_order("gameplay_near_leaf_depth") < node_order("gameplay_near_leaves") &&
                      node_order("gameplay_near_leaves") < node_order("gameplay_far_leaves") &&
                      node_order("gameplay_far_leaves") < node_order("gameplay_grass") &&
                      transparent_node != rendering.nodes.end() &&
                      transparent_node->operation ==
                          R5RenderGraphGraphicsOperation::DrawOrdered &&
                      transparent_node->blend_enable &&
                      transparent_node->blend_mode ==
                          R5RenderGraphBlendMode::DualSource &&
                      transparent_node->depth_test_enable &&
                      !transparent_node->depth_write_enable &&
                      transparent_node->color_attachments.size() == 1U &&
                      transparent_node->color_attachments[0].source ==
                          "gameplay_lighting.sceneColor" &&
                      // R4 order: tone map, water, rain, transparent, then the UI.
                      node_order("gameplay_clouds") <
                          node_order("gameplay_water_scene") &&
                      node_order("gameplay_water_scene") <
                          node_order("gameplay_water") &&
                      node_order("gameplay_water") <
                          node_order("gameplay_rain_streaks") &&
                      node_order("gameplay_rain_streaks") <
                          node_order("gameplay_rain_splashes") &&
                      node_order("gameplay_rain_splashes") <
                          node_order("gameplay_transparent") &&
                      // The PDA shares the image of the UI, which clears it.
                      node_order("gameplay_pda") <
                          node_order("gameplay_transparent") &&
                      node_order("gameplay_transparent") <
                          node_order("gameplay_ui") &&
                      node_order("gameplay_transparent") <
                          node_order("gameplay_sun_shafts") &&
                      node_order("gameplay_sun_shafts") <
                          node_order("gameplay_dof_blur_x") &&
                      node_order("gameplay_dof") <
                          node_order("gameplay_distortion_scene") &&
                      node_order("gameplay_distortion_scene") <
                          node_order("gameplay_distortion") &&
                      node_order("gameplay_distortion") <
                          node_order("gameplay_smaa_edges") &&
                      // The flares belong over the finished edges.
                      node_order("gameplay_smaa_edges") <
                          node_order("gameplay_flares") &&
                      node_order("gameplay_smaa_weights") <
                          node_order("gameplay_fullscreen") &&
                      node_order("gameplay_flares") <
                          node_order("gameplay_scaled_scene") &&
                      opaque_sun_node != rendering.nodes.end() &&
                      opaque_sun_node->stages.size() == 1U &&
                      opaque_sun_node->depth_attachment &&
                      opaque_sun_node->depth_attachment->load_operation ==
                          VK_ATTACHMENT_LOAD_OP_CLEAR &&
                      // What is solid hides many leaves, which cost more.
                      node_order("gameplay_sun_shadow_opaque0") <
                          node_order("gameplay_sun_shadow0") &&
                      // The level first, then its copy, then what moves.
                      node_order("gameplay_level_shadow") <
                          node_order("gameplay_local_shadow_clear") &&
                      node_order("gameplay_local_shadow_clear") <
                          node_order("gameplay_local_shadow_opaque") &&
                      node_order("gameplay_local_shadow_opaque") <
                          node_order("gameplay_local_shadow") &&
                      opaque_sun_node->depth_attachment->layout ==
                          VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                  "the gameplay plan must retain its compute dispatch and indirect stream") &&
           expect(rain_node != rendering.nodes.end() &&
                      rain_node->operation ==
                          R5RenderGraphGraphicsOperation::DrawIndirect &&
                      rain_node->blend_enable && rain_node->depth_test_enable &&
                      !rain_node->depth_write_enable &&
                      rain_node->depth_attachment &&
                      rain_node->depth_attachment->source ==
                          "gameplay_near_solid_depth.depth" &&
                      rain_node->depth_attachment->layout ==
                          VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL &&
                      rain_splash_node != rendering.nodes.end() &&
                      rain_splash_node->depth_attachment &&
                      rain_splash_node->depth_attachment->source ==
                          "gameplay_near_solid_depth.depth",
                  "rain must lower to blended indirect draws with read-only scene depth") &&
           expect(synchronization.nodes.size() == 73U,
                  "the gameplay plan must synchronize host scene uploads, compute writes, and indirect reads") &&
           expect(cull_command_barrier &&
                      cull_command_barrier->source_stage_mask ==
                          VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
                      cull_command_barrier->destination_stage_mask ==
                          VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
                      draw_command_barrier &&
                      draw_command_barrier->source_stage_mask ==
                          VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
                      draw_command_barrier->destination_stage_mask ==
                          VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT &&
                      visible_index_barrier &&
                      visible_index_barrier->source_stage_mask ==
                          VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT &&
                      visible_index_barrier->destination_stage_mask ==
                          VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                  "rain compaction must synchronize prepare, cull, indirect draw, and vertex reads") &&
           expect(rigid_vertex && rigid_vertex->descriptors.size() == 3U,
                  "rigid pulling must read only the frame, the draws and the instances, and the vertices through their addresses") &&
           expect(skinning_compute && skinning_compute->descriptors.size() == 2U,
                  "skinning must reach the vertices only through their addresses") &&
           expect(rigid_fragment && rigid_fragment->descriptors.size() == 4U &&
                      descriptor_matches(*rigid_fragment, "materialTextures", 1U, 0U) &&
                      descriptor_matches(*rigid_fragment, "materialSamplers", 1U, 16U),
                  "materials must use an unbounded image table and bounded sampler table") &&
           expect(cull_compute && cull_compute->descriptors.size() == 10U &&
                      cull_compute->push_constants.size() == 1U,
                  "culling must retain shared inputs, graph outputs, and small execution constants") &&
           expect(sun_cull_compute &&
                      !descriptor_matches(*sun_cull_compute, "materials", 0U, 1U),
                  "sun culling must find the alpha mode in the draw, without a read of the material") &&
           expect(lighting_fragment && lighting_fragment->descriptors.size() == 25U &&
                      descriptor_matches(*lighting_fragment, "environment0", 0U, 1U) &&
                      descriptor_matches(*lighting_fragment, "environment1", 0U, 1U) &&
                      descriptor_matches(*lighting_fragment, "lights", 0U, 1U) &&
                      descriptor_matches(*lighting_fragment, "sunShadow0", 2U, 1U) &&
                      descriptor_matches(*lighting_fragment, "sunShadow1", 2U, 1U) &&
                      descriptor_matches(*lighting_fragment, "sunShadow2", 2U, 1U),
                  "environment and local lighting must retain G-buffer, lights, material curves, sky irradiance, and three sun cascades") &&
           expect(clouds_fragment && clouds_fragment->descriptors.size() == 9U &&
                      descriptor_matches(*clouds_fragment, "sky0", 0U, 1U) &&
                      descriptor_matches(*clouds_fragment, "sky1", 0U, 1U) &&
                      descriptor_matches(*clouds_fragment, "cloud0", 0U, 1U) &&
                      descriptor_matches(*clouds_fragment, "cloud1", 0U, 1U) &&
                      descriptor_matches(*clouds_fragment, "materialSamplers", 1U, 16U),
                  "sky and clouds must retain frame, exposure, depth, cubemaps, weather textures, sun disc, and samplers") &&
           expect(rain_fragment && rain_fragment->descriptors.size() == 3U &&
                      !descriptor_matches(*rain_fragment, "sceneDepth", 2U, 1U) &&
                      rain_splash_vertex &&
                      rain_splash_vertex->descriptors.size() == 3U &&
                      descriptor_matches(*rain_splash_vertex,
                          "geometries", 0U, 1U) &&
                      rain_splash_fragment &&
                      rain_splash_fragment->descriptors.size() == 3U &&
                      !descriptor_matches(*rain_splash_fragment, "sceneDepth", 2U, 1U),
                  "rain shaders must use fixed-function read-only depth instead of sampled depth") &&
           expect(fullscreen_fragment && fullscreen_fragment->descriptors.size() == 12U &&
                      descriptor_matches(*fullscreen_fragment, "sceneColor", 2U, 1U) &&
                      descriptor_matches(*fullscreen_fragment, "uiColor", 2U, 1U),
                  "fullscreen output must only composite the scene, in either size, and the UI") &&
           expect(layout.shared_sets.size() == 2U &&
                      layout.shared_sets[0].descriptor_set == 0U &&
                      layout.shared_sets[1].descriptor_set == 1U,
                  "the matrix must lower the versioned shared ABI to set zero and one");
}

bool shader_reload_recompiles_changed_shared_includes()
{
    MemoryShaderVfs vfs;
    vfs.files = {
        {"graphs/reload.json", R"json({
            "name": "include_reload",
            "nodeFiles": ["nodes/reload.json"],
            "outputs": {"frame": {"source": "reload.frame", "type": "image2d<present_color>"}}
        })json"},
        {"nodes/reload.json", R"json({
            "id": "reload",
            "kind": "graphics",
            "program": {
                "vertex": {"source": "r5/tests/include_reload.hlsl", "entry": "vs_main"},
                "fragment": {"source": "r5/tests/include_reload.hlsl", "entry": "ps_main"}
            },
            "outputs": {
                "frame": {
                    "type": "image2d<present_color>",
                    "extent": "swapchain",
                    "lifetime": "external",
                    "binding": {"class": "color_attachment", "visibility": ["fragment"],
                                "location": 0, "load": "discard", "store": "store"}
                }
            },
            "pipeline": {"topology": "triangle_list", "cull": "none",
                         "depthTest": "disabled", "depthWrite": false, "blend": false}
        })json"},
        {"r5/tests/include_reload.hlsl", R"hlsl(
#include "common/include_reload_color.hlsl"
struct VertexOutput { float4 position : SV_Position; };
VertexOutput vs_main(uint vertex : SV_VertexID)
{
    VertexOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}
struct FragmentOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};
FragmentOutput ps_main()
{
    FragmentOutput output;
    output.frame = XRAY_R5_RELOAD_COLOR;
    return output;
}
)hlsl"},
        {"r5/common/include_reload_color.hlsl",
         "#define XRAY_R5_RELOAD_COLOR float4(0.1, 0.2, 0.3, 1.0)\n"},
    };

    R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs);
    R5RenderGraphRuntime runtime(MemoryShaderVfs::read, &vfs, {}, &compiler);
    std::string diagnostics;
    if (!expect(runtime.stage_reload("graphs/reload.json", diagnostics),
                "the include-reload graph must stage") ||
        !expect(runtime.publish_pending_at_frame_boundary(),
                "the include-reload graph must publish"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto previous_spirv = runtime.active()->shader_artifacts[0].stages[1].spirv;
    vfs.files["r5/common/include_reload_color.hlsl"] =
        "#define XRAY_R5_RELOAD_COLOR float4(0.8, 0.2, 0.1, 1.0)\n";
    vfs.requests.clear();

    if (!expect(runtime.stage_shader_reload(diagnostics),
                "shader-only reload must recompile a changed shared include") ||
        !expect(std::ranges::none_of(vfs.requests, [](const std::string& path) {
                    return path.ends_with(".json");
                }),
                "shader-only include reload must not reread graph JSON") ||
        !expect(std::ranges::find(vfs.requests, std::string_view("r5/common/include_reload_color.hlsl")) !=
                    vfs.requests.end(),
                "the active shader compile must reread its shared include") ||
        !expect(runtime.pending()->shader_artifacts[0].stages[1].spirv != previous_spirv,
                "the changed include must produce replacement fragment SPIR-V") ||
        !expect(runtime.publish_pending_at_frame_boundary(),
                "the ABI-compatible include candidate must publish") ||
        !expect(runtime.active()->generation == 2U,
                "include publication must advance the active generation"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    return true;
}

bool stages_the_runtime_gameplay_graph_end_to_end()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphShaderCompiler compiler(FilesystemShaderVfs::read, &root);
    const std::vector<R5RenderGraphBuiltin> builtins = {
        {"builtin.draw_stream.ui", "draw_stream<ui>"},
        {"builtin.draw_stream.captured_ui", "draw_stream<ui>"},
        {"builtin.draw_stream.wallmarks", "draw_stream<ordered>"},
        {"builtin.draw_stream.water", "draw_stream<ordered>"},
        {"builtin.draw_stream.transparent", "draw_stream<ordered>"},
        {"builtin.draw_stream.distortion", "draw_stream<ordered>"},
        {"builtin.draw_stream.flares", "draw_stream<ordered>"},
        {"builtin.draw.procedural", "draw<procedural>"},
        {"builtin.dispatch.compute", "dispatch<compute>"},
        {"builtin.frame.data", "storage_buffer<R5FrameData>"},
        {"builtin.frame.sunShadowData", "storage_buffer<R5SunShadowData>"},
        {"builtin.frame.drawCount", "uint"},
        {"builtin.frame.viewIndex", "uint"},
        {"builtin.frame.rainViewIndex", "uint"},
        {"builtin.frame.sunCascade0ViewIndex", "uint"},
        {"builtin.frame.sunCascade1ViewIndex", "uint"},
        {"builtin.frame.sunCascade2ViewIndex", "uint"},
        {"builtin.frame.gamma", "float"},
        {"builtin.frame.brightness", "float"},
        {"builtin.frame.contrast", "float"},
        {"builtin.frame.wetViewIndex", "uint"},
        {"builtin.environment.cloud0", "texture2d<environment>"},
        {"builtin.environment.cloud1", "texture2d<environment>"},
        {"builtin.environment.sky0", "texture_cube<environment>"},
        {"builtin.environment.sky1", "texture_cube<environment>"},
        {"builtin.environment.environment0", "texture_cube<environment>"},
        {"builtin.environment.environment1", "texture_cube<environment>"},
        {"builtin.environment.materialCurves", "texture3d<environment>"},
        {"builtin.environment.rain", "texture2d<environment>"},
        {"builtin.environment.rainSplash", "texture2d<environment>"},
        {"builtin.environment.waterNormal", "texture2d<environment>"},
        {"builtin.environment.waterDistortion", "texture2d<environment>"},
        {"builtin.environment.waterFoam", "texture2d<environment>"},
        {"builtin.environment.sunDisc", "texture2d<environment>"},
        {"builtin.environment.reflectionWeapon", "texture_cube<environment>"},
        {"builtin.environment.reflectionWindow", "texture_cube<environment>"},
        {"builtin.environment.reflectionCone", "texture_cube<environment>"},
        {"builtin.environment.smaaArea", "texture2d<environment>"},
        {"builtin.environment.smaaSearch", "texture2d<environment>"},
        {"builtin.environment.noise", "texture2d<environment>"},
        {"builtin.environment.waterFlow", "texture2d<environment>"},
        {"builtin.environment.waterSplashes", "texture2d_array<environment>"},
        {"builtin.environment.colorMap0", "texture2d<environment>"},
        {"builtin.environment.colorMap1", "texture2d<environment>"},
        {"builtin.environment.visorCracks", "texture2d<environment>"},
        {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
        {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
        {"builtin.scene.boxes", "storage_buffer<R5DrawBox>"},
        {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
        {"builtin.scene.grassBlades", "storage_buffer<R5GrassBlade>"},
        {"builtin.scene.grassBatches", "storage_buffer<R5GrassBatch>"},
        {"builtin.scene.grassRuns", "storage_buffer<R5GrassRun>"},
        {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
        {"builtin.scene.localShadows", "storage_buffer<R5LocalShadowRecord>"},
        {"builtin.scene.materialSamplers", "sampler_array<16>"},
        {"builtin.scene.materialTextures", "sampled_image_array"},
        {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
        {"builtin.scene.skinBatches", "storage_buffer<R5SkinBatch>"},
        {"builtin.scene.skinnedVertices", "storage_buffer<R5CanonicalVertex>"},
        {"builtin.scene.skins", "storage_buffer<R5SkinMatrix>"},
    };
    R5RenderGraphRuntime runtime(
        FilesystemShaderVfs::read, &root, builtins, &compiler);
    std::string diagnostics;
    if (!expect(runtime.stage_reload("r5/rendergraphs/gameplay.json",
                    diagnostics),
                "the runtime gameplay graph must stage end to end"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const auto* pending = runtime.pending();
    const bool has_clouds = pending && std::ranges::any_of(
        pending->compiled.nodes, [pending](const auto& compiled_node) {
            return pending->description.nodes[compiled_node.description_index].id ==
                "gameplay_clouds";
        });
    const bool has_cloud0 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.cloud0" &&
                image.format == R5RenderGraphImageFormat::ExternalSampled;
        });
    const bool has_cloud1 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.cloud1" &&
                image.format == R5RenderGraphImageFormat::ExternalSampled;
        });
    const bool has_sky0 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.sky0" &&
                image.lifetime == R5RenderGraphImageLifetime::External;
        });
    const bool has_sky1 = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.sky1" &&
                image.lifetime == R5RenderGraphImageLifetime::External;
        });
    const bool has_rain = pending && std::ranges::any_of(
        pending->compiled.nodes, [pending](const auto& compiled_node) {
            return pending->description.nodes[compiled_node.description_index].id ==
                "gameplay_rain_streaks";
        });
    const bool has_rain_image = pending && pending->resource_plan &&
        std::ranges::any_of(pending->resource_plan->images, [](const auto& image) {
            return image.source == "builtin.environment.rain" &&
                image.format == R5RenderGraphImageFormat::ExternalSampled;
        });
    // Each name of r5_pass_is_off must exist, or its pass would run for nothing.
    R5GpuFrameData calm;
    R5GpuFrameData busy;
    busy.rain_color_and_density[3] = busy.wet_surfaces[0] = busy.sun_shafts[0] =
        busy.depth_of_field[1] = 1.f;
    busy.renderer_settings1[0] = busy.renderer_settings1[2] = 1;
    const auto passes_off = [pending](const R5GpuFrameData& frame) {
        return std::ranges::count_if(pending->description.nodes,
            [&frame](const auto& node) { return r5_pass_is_off(node.id, frame); });
    };
    R5GpuFrameData cellar = busy;
    cellar.sun_direction[3] = -1.f;
    if (!expect(pending && passes_off(calm) == 13 && passes_off(busy) == 0 && passes_off(cellar) == 13,
            "thirteen passes must stop when nothing needs them, and thirteen others without the sun"))
        return false;
    return expect(pending && pending->compiled.nodes.size() == 73U &&
                      has_clouds && has_cloud0 && has_cloud1 &&
                      has_sky0 && has_sky1 && has_rain &&
                      has_rain_image &&
                      pending->resource_plan && pending->layout_plan &&
                      pending->synchronization_plan &&
                      pending->rendering_plan &&
                      pending->rendering_plan->compute_nodes.size() == 31U &&
                      pending->rendering_plan->nodes.size() == 42U,
        "the runtime gameplay candidate must retain sky, clouds, and rain passes");
}
} // namespace r5_gameplay_abi_tests

int R5GameplayAbiTests(int, char**)
{
    using namespace r5_gameplay_abi_tests;

    const bool passed = rain_particle_abi_is_stable() &&
                        rain_simulation_source_retains_r4_behavior_contracts() &&
                        conditions_do_not_guard_buffer_reads() &&
                        rain_streak_source_matches_base_r4_shading() &&
                        rain_splash_source_uses_the_r4_detail_mesh() &&
                        rain_visibility_compaction_has_a_separate_reset_dispatch() &&
                        rain_cull_source_filters_unsupported_blockers() &&
                        compiles_json_driven_gameplay_abi_matrix() &&
                        stages_the_runtime_gameplay_graph_end_to_end() &&
                        shader_reload_recompiles_changed_shared_includes();
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
