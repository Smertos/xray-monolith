#include "ScreenshotRequestQueue.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{
using xray::render::ScreenshotFormat;
using xray::render::ScreenshotRequest;
using xray::render::ScreenshotRequestQueue;

int failures = 0;

void Check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void TestOwnedValuesAndFifoDrain()
{
    ScreenshotRequestQueue queue;
    std::string mutableDomain = "stamp-41";
    std::string mutableName = "capture.jpg";
    const auto first = queue.Enqueue(41, ScreenshotFormat::Jpeg, mutableDomain, mutableName);
    mutableDomain.assign("mutated-domain");
    mutableName.assign("mutated.png");
    const auto second = queue.Enqueue(42, ScreenshotFormat::Png, "stamp-42", "other.png");
    const auto third = queue.Enqueue(43, ScreenshotFormat::Tga, "stamp-43", "third.tga");

    Check(first.accepted && first.id == 1 && first.filename == "capture.jpg",
        "first enqueue reports its owned request identity");
    Check(second.accepted && second.id == 2, "request ids increase in enqueue order");
    Check(third.accepted && third.id == 3, "all supported request formats receive an identity");
    Check(queue.Size() == 3 && !queue.Empty(), "accepted requests remain pending until drained");

    const std::vector<ScreenshotRequest> requests = queue.TakeAll();
    Check(requests.size() == 3, "TakeAll drains the complete batch");
    if (requests.size() == 3)
    {
        Check(requests[0].id == 1 && requests[0].frame == 41 &&
                requests[0].format == ScreenshotFormat::Jpeg && requests[0].filename == "capture.jpg",
            "first drained request preserves owned values after caller mutation");
        Check(requests[1].id == 2 && requests[1].frame == 42 &&
                requests[1].format == ScreenshotFormat::Png && requests[1].filename == "other.png",
            "TakeAll preserves FIFO order and all request fields");
        Check(requests[2].id == 3 && requests[2].frame == 43 &&
                requests[2].format == ScreenshotFormat::Tga && requests[2].filename == "third.tga",
            "TakeAll preserves TGA request identity, frame, format, and filename");
    }
    Check(queue.Empty() && queue.Size() == 0, "TakeAll leaves the queue empty");
    Check(queue.TakeAll().empty(), "a drained batch is not replayed");
}

void TestCapacityAndDiscard()
{
    ScreenshotRequestQueue queue;
    for (std::size_t index = 0; index < ScreenshotRequestQueue::Capacity; ++index)
    {
        const auto result = queue.Enqueue(index, ScreenshotFormat::Tga, "one-timestamp", "full.tga");
        Check(result.accepted && result.id == index + 1, "requests through exact capacity are accepted");
        const std::string expected = index == 0 ? "full.tga" : "full_" + std::to_string(index + 1) + ".tga";
        Check(result.filename == expected, "accepted collisions consume consecutive filename ordinals");
    }

    const auto rejected = queue.Enqueue(99, ScreenshotFormat::Tga, "one-timestamp", "full.tga");
    Check(!rejected.accepted && rejected.id == ScreenshotRequestQueue::Capacity + 1 && rejected.filename.empty(),
        "the ninth request is rejected with an identity but no filename");
    Check(queue.Size() == ScreenshotRequestQueue::Capacity, "rejection does not alter the pending batch");

    const auto drained = queue.TakeAll();
    Check(drained.size() == ScreenshotRequestQueue::Capacity && queue.Empty(),
        "TakeAll retires the full pending batch");
    const auto afterDrain = queue.Enqueue(100, ScreenshotFormat::Tga, "one-timestamp", "full.tga");
    Check(afterDrain.accepted && afterDrain.id == ScreenshotRequestQueue::Capacity + 2 &&
            afterDrain.filename == "full_9.tga",
        "rejection consumes an id but not a filename ordinal, and TakeAll does not reset the domain");

    queue.DiscardAll();
    Check(queue.Empty(), "DiscardAll retires pending requests");
    queue.DiscardAll();
    Check(queue.Empty() && queue.TakeAll().empty(), "DiscardAll is idempotent and discarded work is not replayed");

    const auto afterDiscard = queue.Enqueue(101, ScreenshotFormat::Tga, "one-timestamp", "full.tga");
    Check(afterDiscard.accepted && afterDiscard.id == ScreenshotRequestQueue::Capacity + 3 &&
            afterDiscard.filename == "full_10.tga",
        "request ids and collision ordinals remain monotonic across discard");
}

void TestCollisionNamesAcrossBatchesAndFormats()
{
    ScreenshotRequestQueue queue;
    const auto firstStem = queue.Enqueue(1, ScreenshotFormat::Jpeg, "timestamp-a", "first.jpg");
    const auto secondStem = queue.Enqueue(1, ScreenshotFormat::Jpeg, "timestamp-a", "second.jpg");
    const auto firstStemAgain = queue.Enqueue(1, ScreenshotFormat::Jpeg, "timestamp-a", "first.jpg");
    Check(firstStem.filename == "first.jpg" && secondStem.filename == "second.jpg" &&
            firstStemAgain.filename == "first_2.jpg",
        "multiple stems share a timestamp domain and returning to an old stem continues its count");

    const auto jpg1 = queue.Enqueue(1, ScreenshotFormat::Jpeg, "timestamp-a", "same.jpg");
    const auto png1 = queue.Enqueue(1, ScreenshotFormat::Png, "timestamp-a", "same.png");
    const auto jpg2 = queue.Enqueue(1, ScreenshotFormat::Jpeg, "timestamp-a", "same.jpg");
    Check(jpg1.filename == "same.jpg" && png1.filename == "same.png",
        "the legacy first filename remains unchanged for each extension");
    Check(jpg2.filename == "same_2.jpg", "JPEG and PNG collision counts are independent per filename");
    queue.TakeAll();

    const auto jpg3 = queue.Enqueue(2, ScreenshotFormat::Jpeg, "timestamp-a", "same.jpg");
    const auto png2 = queue.Enqueue(2, ScreenshotFormat::Png, "timestamp-a", "same.png");
    Check(jpg3.filename == "same_3.jpg",
        "same-extension collision ordinals survive TakeAll batches");
    Check(png2.filename == "same_2.png", "collision counts are independent per extension");

    const auto resetJpg = queue.Enqueue(3, ScreenshotFormat::Jpeg, "timestamp-b", "same.jpg");
    const auto resetPng = queue.Enqueue(3, ScreenshotFormat::Png, "timestamp-b", "same.png");
    const auto resetFirstStem = queue.Enqueue(3, ScreenshotFormat::Jpeg, "timestamp-b", "first.jpg");
    Check(resetJpg.filename == "same.jpg" && resetPng.filename == "same.png" &&
            resetFirstStem.filename == "first.jpg",
        "a new timestamp domain resets every per-filename collision count");
}

void TestExtensionEdges()
{
    ScreenshotRequestQueue queue;
    Check(queue.Enqueue(1, ScreenshotFormat::Tga, "edge-a", "capture").filename == "capture",
        "an extensionless first filename is unchanged");
    Check(queue.Enqueue(1, ScreenshotFormat::Tga, "edge-a", "capture").filename == "capture_2",
        "an extensionless collision receives a suffix");

    Check(queue.Enqueue(2, ScreenshotFormat::Jpeg, "edge-b", "dir.v1/capture.jpg").filename == "dir.v1/capture.jpg",
        "dots in directories are not treated as filename extensions");
    Check(queue.Enqueue(2, ScreenshotFormat::Jpeg, "edge-b", "dir.v1/capture.jpg").filename == "dir.v1/capture_2.jpg",
        "collision suffix is inserted before the final extension");
}
} // namespace

int main()
{
    TestOwnedValuesAndFifoDrain();
    TestCapacityAndDiscard();
    TestCollisionNamesAcrossBatchesAndFormats();
    TestExtensionEdges();

    if (failures != 0)
        std::cerr << failures << " screenshot request queue assertion(s) failed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
