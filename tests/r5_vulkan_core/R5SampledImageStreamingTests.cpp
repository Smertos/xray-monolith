#include "R5SampledImageStreaming.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>

namespace r5_sampled_image_streaming_tests
{
using namespace xray::render::r5;

void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void upload_completion_publishes_only_at_its_timeline_value()
{
    R5SampledImageStreamingLedger ledger;
    const auto ticket = ledger.reserve();
    require(ledger.mark_uploading(ticket, 7), "upload transition failed");
    require(ledger.collect_resident(6).empty(), "upload published before completion");
    const auto completed = ledger.collect_resident(7);
    require(completed.size() == 1 && completed[0] == ticket,
        "completed upload did not publish");
    require(ledger.entry(ticket)->residency == R5SampledImageResidency::Resident,
        "resident state was not retained");
}

void retired_slots_reject_late_worker_results()
{
    R5SampledImageStreamingLedger ledger;
    const auto old_ticket = ledger.reserve();
    require(ledger.retire(old_ticket, 4), "retire transition failed");
    require(ledger.collect_retired(3).empty(), "slot recycled before retirement");
    require(ledger.collect_retired(4).size() == 1, "retirement did not complete");
    const auto new_ticket = ledger.reserve();
    require(new_ticket.slot == old_ticket.slot && new_ticket.generation != old_ticket.generation,
        "retired slot did not advance generation");
    require(!ledger.mark_uploading(old_ticket, 9), "late result mutated recycled slot");
}

void failed_preparation_keeps_a_live_fallback_ticket()
{
    R5SampledImageStreamingLedger ledger;
    const auto ticket = ledger.reserve();
    require(ledger.mark_failed(ticket), "preparation failure transition failed");
    require(ledger.entry(ticket) &&
            ledger.entry(ticket)->residency == R5SampledImageResidency::Failed,
        "failed preparation did not preserve its live fallback ticket");
    require(ledger.collect_resident(100).empty(),
        "failed preparation was incorrectly published as resident");
}

void staging_chunks_are_reused_only_after_timeline_completion()
{
    R5SampledImageStagingLayout layout(1024);
    R5SampledImageStagingRange first;
    R5SampledImageStagingRange second;
    R5SampledImageStagingRange reused;
    require(layout.reserve(600, 16, 0, first), "first staging reserve failed");
    layout.submit(first, 5);
    require(layout.reserve(600, 16, 4, second), "second staging reserve failed");
    require(second.chunk != first.chunk, "in-flight staging chunk was reused");
    require(layout.reserve(600, 16, 5, reused), "completed staging reserve failed");
    require(reused.chunk == first.chunk && reused.offset == 0,
        "completed staging chunk was not reset and reused");
}

void oversize_upload_gets_a_dedicated_chunk()
{
    R5SampledImageStagingLayout layout(1024);
    R5SampledImageStagingRange range;
    require(layout.reserve(1500, 256, 0, range), "oversize staging reserve failed");
    require(layout.chunks().size() == 1 && layout.chunks()[0].dedicated &&
            layout.chunks()[0].capacity >= 1500,
        "oversize upload did not get a dedicated chunk");
}

void cancelled_batch_releases_its_staging_chunk()
{
    R5SampledImageStagingLayout layout(1024);
    R5SampledImageStagingRange first;
    R5SampledImageStagingRange retry;
    require(layout.reserve(800, 16, 0, first), "cancelled staging reserve failed");
    layout.submit(first, 9);
    layout.cancel(9);
    require(layout.reserve(800, 16, 0, retry), "retry staging reserve failed");
    require(retry.chunk == first.chunk && retry.offset == 0,
        "cancelled batch did not release its staging chunk");
}

void a_chunk_without_a_buffer_does_not_block_later_uploads()
{
    R5SampledImageStagingLayout layout(1024);
    R5SampledImageStagingRange regular;
    R5SampledImageStagingRange oversize;
    require(layout.reserve(800, 16, 0, regular) &&
            layout.reserve(5000, 16, 0, oversize),
        "staging reserve failed");
    layout.truncate(1);
    require(layout.chunks().size() == 1, "unbacked staging chunk was kept");
    R5SampledImageStagingRange next;
    require(layout.reserve(100, 16, 0, next) && next.chunk == regular.chunk,
        "a later upload did not use the remaining chunk");
}

// An image whose mip n holds only the value n.
R5PreparedSampledImage image_with_mips(std::uint32_t extent, std::uint32_t mips)
{
    R5PreparedSampledImage image;
    image.width = image.height = extent;
    image.mip_levels = mips;
    image.array_layers = 1;
    for (std::uint32_t mip = 0; mip != mips; ++mip, extent = std::max(extent / 2, 1u))
    {
        const std::size_t size = std::size_t{4} * extent * extent;
        image.subresources.push_back({mip, 0, extent, extent, image.data.size(), size});
        image.data.resize(image.data.size() + size, static_cast<std::byte>(mip));
    }
    return image;
}

void texture_lod_skips_the_mips_that_r4_skips()
{
    const std::vector<std::string> reduced = {"detail\\detail_beton"};
    const std::string listed = "gamedata\\textures\\detail\\detail_beton_bump#.dds";
    const std::string other = "gamedata\\textures\\wall\\wall_beton.dds";
    constexpr std::array<std::uint32_t, 5> listed_mips = {0, 1, 1, 2, 2};
    constexpr std::array<std::uint32_t, 5> other_mips = {0, 0, 1, 1, 2};
    for (int lod = 0; lod != 5; ++lod)
    {
        require(r4_texture_skipped_mips(listed, lod, reduced) == listed_mips[lod],
            "a texture of reduce_lod_texture_list has the wrong size");
        require(r4_texture_skipped_mips(other, lod, reduced) == other_mips[lod],
            "a texture outside the list has the wrong size");
    }
}

void dropping_mips_keeps_the_smaller_ones()
{
    R5PreparedSampledImage image = image_with_mips(16, 5);
    r5_drop_mips(image, 2);
    require(image.width == 4 && image.height == 4 && image.mip_levels == 3 &&
            image.subresources.size() == 3 && image.data.size() == (16 + 4 + 1) * 4 &&
            valid(validate_texture_image(image.description())),
        "the smaller mips do not form a valid image");
    for (std::uint32_t mip = 0; mip != 3; ++mip)
        require(image.subresources[mip].mip_level == mip &&
                image.data[image.subresources[mip].data_offset] ==
                    static_cast<std::byte>(mip + 2),
            "a mip lost its pixels");

    // UI textures and lightmaps have a single mip.
    R5PreparedSampledImage single = image_with_mips(16, 1);
    r5_drop_mips(single, 2);
    require(single.width == 16 && single.data.size() == 16 * 16 * 4,
        "an image without smaller mips changed");
}

void images_shrink_to_fit_the_memory_budget()
{
    // About 5.3 MB, 1.3 MB, 0.3 MB.
    const R5PreparedSampledImage image = image_with_mips(1024, 11);
    constexpr std::uint64_t mb = 1024 * 1024;
    require(r5_mips_over_budget(image, 0, 100 * mb) == 0, "a free budget shrank an image");
    require(r5_mips_over_budget(image, 88 * mb, 100 * mb) == 1, "one mip must be enough");
    require(r5_mips_over_budget(image, 200 * mb, 100 * mb) == 4,
        "a full budget must stop at 64 pixels");
    require(r5_mips_over_budget(image_with_mips(1024, 1), 200 * mb, 100 * mb) == 0,
        "an image without smaller mips cannot shrink");
}
} // namespace r5_sampled_image_streaming_tests

int R5SampledImageStreamingTests(int, char**)
{
    using namespace r5_sampled_image_streaming_tests;

    texture_lod_skips_the_mips_that_r4_skips();
    dropping_mips_keeps_the_smaller_ones();
    images_shrink_to_fit_the_memory_budget();
    upload_completion_publishes_only_at_its_timeline_value();
    retired_slots_reject_late_worker_results();
    failed_preparation_keeps_a_live_fallback_ticket();
    staging_chunks_are_reused_only_after_timeline_completion();
    oversize_upload_gets_a_dedicated_chunk();
    cancelled_batch_releases_its_staging_chunk();
    a_chunk_without_a_buffer_does_not_block_later_uploads();
    return EXIT_SUCCESS;
}
