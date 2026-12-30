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

    // The loader leaves the largest mips of a file out of its copy.
    const R5PreparedSampledImage whole = image_with_mips(16, 5);
    const R5PreparedSampledImage copy = r5_prepare_image(whole.description(), 2);
    require(copy.data == image.data && copy.width == 4 && copy.height == 4 && copy.mip_levels == 3 &&
            valid(validate_texture_image(copy.description())),
        "a copy without the largest mips is not the image without them");
    require(copy.data.capacity() == copy.data.size(), "the copy grew in steps");
    require(r5_prepare_image(whole.description(), 0).data == whole.data &&
            r5_prepare_image(whole.description(), 99).mip_levels == 1,
        "the copy has too few or too many mips");

    // UI textures and lightmaps have a single mip.
    R5PreparedSampledImage single = image_with_mips(16, 1);
    r5_drop_mips(single, 2);
    require(single.width == 16 && single.data.size() == 16 * 16 * 4,
        "an image without smaller mips changed");
}

template <std::size_t Size>
std::uint8_t largest_alpha(TextureFormat format, const std::array<unsigned, Size>& bytes)
{
    std::array<std::byte, Size> data;
    std::ranges::transform(bytes, data.begin(), [](unsigned value) { return static_cast<std::byte>(value); });
    return r5_largest_alpha(format, data);
}

void an_empty_cutout_is_found_in_each_format()
{
    using enum TextureFormat;
    // Two mips in which all indices are 3, like the empty branches of the stock trees.
    require(largest_alpha<16>(Bc1Unorm, {0, 0, 0, 0, 255, 255, 255, 255, 0, 0, 0, 0, 255, 255, 255, 255}) == 0,
        "an empty BC1 image is not empty");
    require(largest_alpha<16>(Bc1Unorm, {0, 0, 0, 0, 255, 255, 255, 255, 0, 0, 0, 0, 255, 255, 127, 255}) == 255,
        "a texel of the last BC1 mip was missed");
    require(largest_alpha<8>(Bc1Unorm, {1, 0, 0, 0, 255, 255, 255, 255}) == 255,
        "BC1 with four colors has no transparent index");

    require(largest_alpha<16>(Bc2Unorm, {0, 0, 0, 0xb0, 0x0a}) == 187, "wrong alpha of BC2");

    require(largest_alpha<16>(Bc3Unorm, {150, 3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}) == 150,
        "BC3 with eight steps has more than its larger end");
    require(largest_alpha<16>(Bc3Unorm, {3, 150}) == 150, "BC3 with six steps has more than its larger end");
    // Index 7 in the last texel.
    require(largest_alpha<16>(Bc3Unorm, {3, 150, 0, 0, 0, 0, 0, 0xe0}) == 255,
        "the opaque index of BC3 was missed");

    require(largest_alpha<8>(Rgba8Unorm, {255, 255, 255, 7, 255, 255, 255, 9}) == 9, "wrong alpha of RGBA");
    require(largest_alpha<8>(Bc4Unorm, {}) == 255, "a format without alpha is opaque");
}

void images_shrink_to_fit_the_memory_limit()
{
    // About 22 MB, 5.6 MB, 1.4 MB, 0.3 MB.
    R5PreparedSampledImage image = image_with_mips(2048, 12);
    constexpr std::uint64_t mb = 1024 * 1024;
    constexpr std::uint64_t limit = 2000 * mb;
    const auto mips = [&](std::uint64_t room) {
        return r5_mips_over_limit(image, limit - room, limit); };
    require(mips(R5TextureShrinkRoom) == 0, "free memory shrank an image");
    require(mips(R5TextureShrinkRoom - 1) == 1 && mips(R5TextureShrinkRoom / 2) == 1,
        "a little less room must cost one mip");
    require(mips(R5TextureShrinkRoom / 2 - 1) == 2 && mips(2 * mb) == 2,
        "half of that must cost two");
    require(mips(mb) == 3, "an image must fit the room that is left");
    require(mips(0) == 3 && r5_mips_over_limit(image, 2 * limit, limit) == 3,
        "full memory must stop at 256 pixels");
    require(r5_mips_over_limit(image_with_mips(1024, 1), limit, limit) == 0 &&
            r5_mips_over_limit(image_with_mips(256, 9), limit, limit) == 0,
        "an image without smaller mips, or with 256 pixels, cannot shrink");
    image.cutout = true;
    require(mips(R5TextureShrinkRoom - 1) == 1 && mips(0) == 2,
        "a cut-out image must keep 512 pixels");
}

void the_limit_leaves_memory_to_the_system()
{
    constexpr std::uint64_t gb = 1024ULL * 1024 * 1024;
    require(r5_texture_memory_limit({.used = gb, .budget = 10 * gb}) == 10 * gb / 10 * 9,
        "a dedicated GPU must use its own budget");
    require(r5_texture_memory_limit({.used = gb, .budget = 10 * gb, .shared = false,
                .system_available = 2 * gb}) == 10 * gb / 10 * 9,
        "a dedicated GPU does not take system memory");
    require(r5_texture_memory_limit({.used = gb, .budget = 10 * gb, .shared = true,
                .system_available = 3 * gb}) == 3 * gb,
        "shared memory must leave 1 GB to the system");
    require(r5_texture_memory_limit({.used = 2 * gb, .budget = 10 * gb, .shared = true,
                .system_available = gb / 2}) == 2 * gb,
        "without free system memory nothing more may load");
    require(r5_texture_memory_limit({.used = gb, .budget = 2 * gb, .shared = true,
                .system_available = 8 * gb}) == 2 * gb / 10 * 9,
        "the smaller of both limits counts");
    require(r5_texture_memory_limit({.used = gb, .budget = 0, .shared = true}) ==
            std::numeric_limits<std::uint64_t>::max(),
        "without any knowledge there is no limit");
    require(r5_available_system_memory() > 16 * 1024 * 1024, "the free system memory is unknown");
}

void a_reload_keeps_its_ticket()
{
    R5SampledImageStreamingLedger ledger;
    const auto ticket = ledger.reserve();
    require(!ledger.mark_reloading(ticket), "an image without a first version was loaded again");
    require(ledger.mark_uploading(ticket, 1) && ledger.collect_resident(1).size() == 1 &&
            ledger.mark_reloading(ticket) && !ledger.mark_reloading(ticket),
        "a resident image could not be loaded again exactly once");
    require(ledger.mark_uploading(ticket, 2) && ledger.collect_resident(2).size() == 1,
        "the new version was not published");
}
} // namespace r5_sampled_image_streaming_tests

int R5SampledImageStreamingTests(int, char**)
{
    using namespace r5_sampled_image_streaming_tests;

    texture_lod_skips_the_mips_that_r4_skips();
    dropping_mips_keeps_the_smaller_ones();
    an_empty_cutout_is_found_in_each_format();
    images_shrink_to_fit_the_memory_limit();
    the_limit_leaves_memory_to_the_system();
    a_reload_keeps_its_ticket();
    upload_completion_publishes_only_at_its_timeline_value();
    retired_slots_reject_late_worker_results();
    failed_preparation_keeps_a_live_fallback_ticket();
    staging_chunks_are_reused_only_after_timeline_completion();
    oversize_upload_gets_a_dedicated_chunk();
    cancelled_batch_releases_its_staging_chunk();
    a_chunk_without_a_buffer_does_not_block_later_uploads();
    return EXIT_SUCCESS;
}
