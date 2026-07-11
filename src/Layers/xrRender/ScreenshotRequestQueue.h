#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace xray::render
{
enum class ScreenshotFormat : std::uint8_t
{
    Jpeg,
    Png,
    Tga,
};

struct ScreenshotRequest
{
    std::uint64_t id = 0;
    std::uint64_t frame = 0;
    ScreenshotFormat format = ScreenshotFormat::Jpeg;
    std::string filename;
};

struct ScreenshotEnqueueResult
{
    bool accepted = false;
    std::uint64_t id = 0;
    std::string filename;
};

class ScreenshotRequestQueue
{
public:
    static constexpr std::size_t Capacity = 8;

    ScreenshotEnqueueResult Enqueue(
        std::uint64_t frame, ScreenshotFormat format, std::string collisionDomain, std::string filename);
    bool Empty() const noexcept;
    std::size_t Size() const noexcept;
    std::vector<ScreenshotRequest> TakeAll();
    void DiscardAll() noexcept;

private:
    std::string MakeUniqueFilename(std::string collisionDomain, std::string filename);

    std::uint64_t nextId_ = 1;
    std::deque<ScreenshotRequest> pending_;
    std::string collisionDomain_;
    std::unordered_map<std::string, std::size_t> filenameUses_;
};
} // namespace xray::render
