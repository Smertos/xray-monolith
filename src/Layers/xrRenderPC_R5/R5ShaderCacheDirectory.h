#pragma once

#ifndef XR_MODULES
#include "R5ShaderCache.h"
#endif

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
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

    using Locate = std::function<std::filesystem::path()>;

    // The first read or write calls locate; an empty path means "no cache". It
    // also deletes all cache files if they need more than maximum_bytes, which
    // removes the entries of shaders that have changed since.
    explicit R5ShaderCacheDirectory(Locate locate, Report report = nullptr,
        std::uintmax_t maximum_bytes = DefaultMaximumBytes) noexcept;

    bool read(std::string_view identity, std::vector<std::byte>& bytes) noexcept override;
    bool replace(std::string_view identity, const std::vector<std::byte>& bytes) noexcept override;

private:
    bool prepare() noexcept;
    std::filesystem::path file(std::string_view identity) const;
    void limit_size();
    void report_failure(const char* action, const std::string& reason) noexcept;

    Locate locate_;
    Report report_ = nullptr;
    std::uintmax_t maximum_bytes_ = 0;
    std::once_flag prepared_;
    std::filesystem::path directory_;
    std::string instance_;
    std::atomic<std::uint32_t> next_temporary_ = 0;
    std::atomic<bool> failure_reported_ = false;
};
}
