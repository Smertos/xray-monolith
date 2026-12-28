#ifdef XR_MODULES
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure;
#endif
#ifndef XR_MODULES
#include "ScreenshotRequestQueue.h"
#endif

#include <iterator>
#include <utility>

namespace xray::render
{
namespace
{
std::size_t ExtensionPosition(const std::string& filename)
{
    const std::size_t slash = filename.find_last_of("/\\");
    const std::size_t dot = filename.find_last_of('.');
    return dot != std::string::npos && (slash == std::string::npos || dot > slash) ? dot : filename.size();
}

std::string AddCollisionSuffix(const std::string& filename, std::size_t ordinal)
{
    const std::size_t suffixPosition = ExtensionPosition(filename);

    std::string unique;
    unique.reserve(filename.size() + 24);
    unique.append(filename, 0, suffixPosition);
    unique.push_back('_');
    unique += std::to_string(ordinal);
    unique.append(filename, suffixPosition, std::string::npos);
    return unique;
}
} // namespace

ScreenshotEnqueueResult ScreenshotRequestQueue::Enqueue(
    std::uint64_t frame, ScreenshotFormat format, std::string collisionDomain, std::string filename)
{
    const std::uint64_t id = nextId_++;
    if (pending_.size() >= Capacity)
        return {false, id, {}};

    ScreenshotRequest request;
    request.id = id;
    request.frame = frame;
    request.format = format;
    request.filename = MakeUniqueFilename(std::move(collisionDomain), std::move(filename));
    pending_.push_back(std::move(request));
    return {true, id, pending_.back().filename};
}

bool ScreenshotRequestQueue::Empty() const noexcept
{
    return pending_.empty();
}

std::size_t ScreenshotRequestQueue::Size() const noexcept
{
    return pending_.size();
}

std::vector<ScreenshotRequest> ScreenshotRequestQueue::TakeAll()
{
    std::vector<ScreenshotRequest> requests;
    requests.reserve(pending_.size());
    std::move(pending_.begin(), pending_.end(), std::back_inserter(requests));
    pending_.clear();
    return requests;
}

void ScreenshotRequestQueue::DiscardAll() noexcept
{
    pending_.clear();
}

std::string ScreenshotRequestQueue::MakeUniqueFilename(std::string collisionDomain, std::string filename)
{
    if (collisionDomain != collisionDomain_)
    {
        collisionDomain_ = std::move(collisionDomain);
        filenameUses_.clear();
    }

    std::size_t& uses = filenameUses_[filename];
    ++uses;
    if (uses == 1)
        return filename;

    return AddCollisionSuffix(filename, uses);
}
} // namespace xray::render
