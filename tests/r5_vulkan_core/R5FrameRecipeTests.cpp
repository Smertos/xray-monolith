#include "R5FrameRecipe.h"
#include "R5FrameResources.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace r5_frame_recipe_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

R5FrameResourceDeclaration image(R5FrameResource semantic,
                                 R5FrameResourceLifetime lifetime = R5FrameResourceLifetime::Extent)
{
    return {
        .semantic = semantic,
        .lifetime = lifetime,
    };
}

R5FrameResourceUse write(R5FrameResource resource,
                         VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
{
    return {
        .resource = resource,
        .access = R5FrameAccess::Write,
        .layout = layout,
        .stage_mask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .access_mask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
    };
}

R5FrameResourceUse read(R5FrameResource resource,
                        VkImageLayout layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
{
    return {
        .resource = resource,
        .access = R5FrameAccess::Read,
        .layout = layout,
        .stage_mask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        .access_mask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
    };
}

bool accepts_the_current_unlit_recipe()
{
    const R5FrameRecipe recipe = r5_unlit_frame_recipe();
    R5CompiledFrameRecipe compiled;
    std::string diagnostics;
    return expect(compile_r5_frame_recipe(recipe, compiled, diagnostics),
                  "the current unlit frame recipe must validate") &&
           expect(recipe.resources.size() == static_cast<std::size_t>(R5FrameResource::Count),
                  "the frame recipe must name every full-lighting semantic") &&
           expect(compiled.passes.size() == recipe.passes.size(),
                  "every ordered pass must produce a compiled synchronization step") &&
           expect(
               compiled.passes[0].barriers.size() == 3 &&
                   compiled.passes[1].barriers.size() == 3 &&
                   compiled.passes[2].barriers.size() == 1 &&
                   compiled.passes[3].barriers.size() == 2 &&
                   compiled.passes[4].barriers.size() == 2 &&
                   compiled.passes[4].dynamic_rendering &&
                   compiled.passes[5].barriers.size() == 1 &&
                   compiled.final_barriers.size() == 1 &&
                   compiled.final_barriers[0].resource ==
                       R5FrameResource::LightAccumulator,
               "the unlit recipe must compile its exact attachment transitions") &&
           expect(compiled.passes[4].name == "post-combine-naa",
                  "the frame recipe must route scene color through R4 combine_2_NAA") &&
           expect(compiled.passes.back().name == "present",
                  "the current recipe must terminate in presentation");
}

bool rejects_undeclared_reads_and_missing_producers()
{
    R5FrameRecipe recipe;
    recipe.passes.push_back({
        .name = "compose",
        .uses = {read(R5FrameResource::SceneColor)},
    });
    R5CompiledFrameRecipe compiled;
    std::string diagnostics;
    if (!expect(!compile_r5_frame_recipe(recipe, compiled, diagnostics),
                "undeclared resources must be rejected") ||
        !expect(diagnostics.find("undeclared") != std::string::npos,
                "undeclared-resource diagnostics must identify the failure"))
    {
        return false;
    }

    recipe.resources.push_back(image(R5FrameResource::SceneColor));
    return expect(!compile_r5_frame_recipe(recipe, compiled, diagnostics),
                  "reads without a producer must be rejected") &&
           expect(diagnostics.find("no producer") != std::string::npos,
                  "missing-producer diagnostics must identify the failure");
}

bool rejects_write_hazards_and_invalid_layouts()
{
    R5FrameRecipe recipe;
    recipe.resources.push_back(image(R5FrameResource::SceneColor));
    recipe.passes = {
        {.name = "first", .uses = {write(R5FrameResource::SceneColor)}},
        {.name = "second", .uses = {write(R5FrameResource::SceneColor)}},
    };
    R5CompiledFrameRecipe compiled;
    std::string diagnostics;
    if (!expect(!compile_r5_frame_recipe(recipe, compiled, diagnostics),
                "unconsumed write-after-write hazards must be rejected") ||
        !expect(diagnostics.find("write-after-write") != std::string::npos,
                "write hazard diagnostics must identify the failure"))
    {
        return false;
    }

    recipe.passes.resize(1);
    recipe.passes[0].uses[0].layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return expect(!compile_r5_frame_recipe(recipe, compiled, diagnostics),
                  "writes in read-only layouts must be rejected") &&
           expect(diagnostics.find("invalid layout") != std::string::npos,
                  "invalid-layout diagnostics must identify the failure");
}

bool rejects_history_misuse()
{
    R5FrameRecipe recipe;
    recipe.resources.push_back(
        image(R5FrameResource::LuminanceHistory, R5FrameResourceLifetime::History));
    auto history_write = write(R5FrameResource::LuminanceHistory, VK_IMAGE_LAYOUT_GENERAL);
    history_write.history = R5FrameHistoryRole::Previous;
    history_write.stage_mask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    history_write.access_mask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    recipe.passes.push_back({
        .name = "adapt",
        .uses = {history_write},
    });

    R5CompiledFrameRecipe compiled;
    std::string diagnostics;
    return expect(!compile_r5_frame_recipe(recipe, compiled, diagnostics),
                  "writes to previous-frame history must be rejected") &&
           expect(diagnostics.find("history") != std::string::npos,
                  "history diagnostics must identify the failure");
}

bool publishes_extent_resources_transactionally()
{
    const VkExtent2D extent = {1920, 1080};
    R5FrameResources active;
    R5FrameResources candidate(VK_NULL_HANDLE, nullptr, extent, 2);
    const std::vector<VkImage> external_images = {reinterpret_cast<VkImage>(1),
                                                  reinterpret_cast<VkImage>(2)};
    const std::vector<VkImageView> external_views = {reinterpret_cast<VkImageView>(3),
                                                     reinterpret_cast<VkImageView>(4)};
    const std::vector<VkImage> owned_images = {reinterpret_cast<VkImage>(5),
                                               reinterpret_cast<VkImage>(6)};
    const std::vector<R5VulkanAllocation> owned_memories(2);
    const std::vector<VkImageView> owned_views = {reinterpret_cast<VkImageView>(9),
                                                  reinterpret_cast<VkImageView>(10)};

    if (!candidate.adopt_external(R5FrameResource::FinalSdr, VK_FORMAT_B8G8R8A8_SRGB,
                                  external_images, external_views) ||
        !candidate.adopt_owned(R5FrameResource::SceneColor,
                               VK_FORMAT_R16G16B16A16_SFLOAT, owned_images,
                               owned_memories, owned_views) ||
        !candidate.adopt_owned(R5FrameResource::PositionNormalMaterial,
                               VK_FORMAT_R16G16B16A16_SFLOAT, owned_images, owned_memories,
                               owned_views) ||
        !candidate.adopt_owned(R5FrameResource::AlbedoGloss,
                               VK_FORMAT_R8G8B8A8_UNORM, owned_images,
                               owned_memories, owned_views) ||
        !candidate.adopt_owned(R5FrameResource::LightAccumulator,
                               VK_FORMAT_R16G16B16A16_SFLOAT, owned_images,
                               owned_memories, owned_views) ||
        !candidate.adopt_owned(R5FrameResource::DepthCoverage, VK_FORMAT_D32_SFLOAT, owned_images,
                               owned_memories, owned_views))
    {
        return expect(false, "valid frame-resource payloads must be adopted");
    }

    std::string diagnostics;
    if (!expect(publish_r5_frame_resources(active, std::move(candidate), r5_unlit_frame_recipe(),
                                           diagnostics),
                "a complete candidate resource set must publish") ||
        !expect(active.extent().width == 1920 && active.image_count() == 2 &&
                    active.format(R5FrameResource::DepthCoverage) == VK_FORMAT_D32_SFLOAT,
                "published resources must retain extent, count, and format"))
    {
        return false;
    }

    R5FrameResources incomplete(VK_NULL_HANDLE, nullptr, {1280, 720}, 2);
    incomplete.adopt_external(R5FrameResource::FinalSdr, VK_FORMAT_B8G8R8A8_SRGB, external_images,
                              external_views);
    return expect(!publish_r5_frame_resources(active, std::move(incomplete),
                                              r5_unlit_frame_recipe(), diagnostics),
                  "an incomplete replacement must be rejected") &&
           expect(active.extent().width == 1920 && active.image_count() == 2,
                  "a rejected replacement must leave active resources untouched");
}
} // namespace r5_frame_recipe_tests

int R5FrameRecipeTests(int, char**)
{
    using namespace r5_frame_recipe_tests;

    if (!accepts_the_current_unlit_recipe() || !rejects_undeclared_reads_and_missing_producers() ||
        !rejects_write_hazards_and_invalid_layouts() || !rejects_history_misuse() ||
        !publishes_extent_resources_transactionally())
    {
        return EXIT_FAILURE;
    }
    std::cout << "R5 frame recipe tests passed\n";
    return EXIT_SUCCESS;
}
