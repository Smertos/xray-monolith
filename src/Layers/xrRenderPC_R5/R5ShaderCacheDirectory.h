#pragma once

#include "R5ShaderCache.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

namespace xray::render::r5
{
// Cache files on disk. It does not use the engine's file locator, whose file
// list other threads search without a lock. Every failure only means "no cache"
// and the first one is reported. Safe to use from several threads, and by
// several game instances with the same directory.
class R5ShaderCacheDirectory final : public R5ShaderCacheStorage
{
public:
    using Report = void (*)(const char* message);
    static constexpr std::uintmax_t DefaultMaximumBytes = 128U * 1024U * 1024U;

    // Deletes all cache files if they need more than maximum_bytes. This also
    // removes the entries of shaders that have changed since.
    explicit R5ShaderCacheDirectory(std::filesystem::path directory, Report report = nullptr,
        std::uintmax_t maximum_bytes = DefaultMaximumBytes) noexcept;

    bool read(std::string_view identity, std::vector<std::byte>& bytes) noexcept override;
    bool replace(std::string_view identity, const std::vector<std::byte>& bytes) noexcept override;

private:
    std::filesystem::path file(std::string_view identity) const;
    void limit_size(std::uintmax_t maximum_bytes);
    void report_failure(const char* action, const std::string& reason) noexcept;

    std::filesystem::path directory_;
    Report report_ = nullptr;
    std::string instance_;
    std::atomic<std::uint32_t> next_temporary_ = 0;
    std::atomic<bool> failure_reported_ = false;
};
}
