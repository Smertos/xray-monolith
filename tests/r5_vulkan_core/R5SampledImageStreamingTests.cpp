#include "R5SampledImageStreaming.h"

#include <cstdlib>
#include <iostream>

namespace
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
}

int main()
{
    upload_completion_publishes_only_at_its_timeline_value();
    retired_slots_reject_late_worker_results();
    failed_preparation_keeps_a_live_fallback_ticket();
    staging_chunks_are_reused_only_after_timeline_completion();
    oversize_upload_gets_a_dedicated_chunk();
    cancelled_batch_releases_its_staging_chunk();
    a_chunk_without_a_buffer_does_not_block_later_uploads();
    return EXIT_SUCCESS;
}
