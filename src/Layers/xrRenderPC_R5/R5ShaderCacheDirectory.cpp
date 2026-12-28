#ifdef XR_MODULES
#include <locale.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure3;
#endif
#ifndef XR_MODULES
#include "R5ShaderCacheDirectory.h"
#endif

#include <algorithm>
#include <chrono>
#include <fstream>
#include <random>
#include <system_error>
#include <thread>
#include <utility>

namespace xray::render::r5
{
namespace
{
constexpr std::string_view EntrySuffix = ".spv-cache";
constexpr std::string_view TemporarySuffix = ".cache-tmp";

#if defined(_WIN32)
// Windows does not replace a file while another thread or instance has it open.
bool is_in_use(const std::error_code& error, const std::filesystem::path& file)
{
    constexpr int AccessDenied = 5;
    constexpr int SharingViolation = 32;
    if (error == std::error_code(SharingViolation, std::system_category()))
        return true;
    if (error != std::error_code(AccessDenied, std::system_category()))
        return false;
    // The same error stands for a read-only file, a directory and missing rights.
    std::error_code ignored;
    const std::filesystem::file_status status = std::filesystem::status(file, ignored);
    return std::filesystem::is_regular_file(status) &&
        (status.permissions() & std::filesystem::perms::owner_write) != std::filesystem::perms::none;
}
#endif
}

R5ShaderCacheDirectory::R5ShaderCacheDirectory(
    Locate locate, Report report, std::uintmax_t maximum_bytes) noexcept
    : locate_(std::move(locate)), report_(report), maximum_bytes_(maximum_bytes)
{
}

bool R5ShaderCacheDirectory::prepare() noexcept
{
    std::call_once(prepared_, [this] {
        try
        {
            std::random_device random;
            instance_ = std::to_string(random()) + "-" + std::to_string(random());
            directory_ = locate_();
            if (directory_.empty())
                report_failure("find", "its directory is unknown");
            else
                limit_size();
        }
        catch (const std::exception& error)
        {
            directory_.clear();
            report_failure("find", error.what());
        }
    });
    return !directory_.empty();
}

std::filesystem::path R5ShaderCacheDirectory::file(std::string_view identity) const
{
    std::string name(identity);
    std::ranges::replace(name, '/', '_');
    std::ranges::replace(name, '\\', '_');
    return directory_ / (name += EntrySuffix);
}

void R5ShaderCacheDirectory::limit_size()
{
    std::error_code error;
    std::uintmax_t total = 0;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator entry(directory_, error), end;
         !error && entry != end; entry.increment(error))
    {
        std::error_code entry_error;
        const std::filesystem::path extension = entry->path().extension();
        const bool temporary = extension == TemporarySuffix;
        if ((!temporary && extension != EntrySuffix) || !entry->is_regular_file(entry_error))
            continue;
        const std::uintmax_t size = entry->file_size(entry_error);
        if (entry_error)
            continue;
        total += size;
        // A recent temporary file can belong to another running instance.
        if (temporary && std::filesystem::file_time_type::clock::now() -
                entry->last_write_time(entry_error) < std::chrono::hours(1))
        {
            continue;
        }
        files.push_back(entry->path());
    }
    if (total <= maximum_bytes_)
        return;
    for (const std::filesystem::path& path : files)
        std::filesystem::remove(path, error);
}

bool R5ShaderCacheDirectory::read(
    std::string_view identity, std::vector<std::byte>& bytes) noexcept
{
    bytes.clear();
    if (!prepare())
        return false;
    try
    {
        std::ifstream input(file(identity), std::ios::binary | std::ios::ate);
        const std::streamoff size = input ? static_cast<std::streamoff>(input.tellg()) : -1;
        if (size <= 0)
            return false;
        bytes.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        if (input.read(reinterpret_cast<char*>(bytes.data()), size))
            return true;
        bytes.clear();
        report_failure("read", "short read");
    }
    catch (const std::exception& error)
    {
        bytes.clear();
        report_failure("read", error.what());
    }
    return false;
}

bool R5ShaderCacheDirectory::replace(
    std::string_view identity, const std::vector<std::byte>& bytes) noexcept
{
    if (!prepare())
        return false;
    try
    {
        const std::filesystem::path destination = file(identity);
        std::filesystem::path temporary = destination;
        temporary += "." + instance_ + "-" + std::to_string(next_temporary_++);
        temporary += TemporarySuffix;

        std::error_code error;
        std::filesystem::create_directories(directory_, error);
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output)
        {
            report_failure("write", error ? error.message() : "cannot create a file");
            return false;
        }
        output.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
        // Reports a full disk, which write() can still hide in its buffer.
        output.close();
        const bool written = !output.fail();
        if (written)
            std::filesystem::rename(temporary, destination, error);
#if defined(_WIN32)
        for (int attempt = 0; written && attempt != 50 && is_in_use(error, destination); ++attempt)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            std::filesystem::rename(temporary, destination, error);
        }
#endif
        if (written && !error)
            return true;
        report_failure("write", written ? error.message() : "the disk may be full");
        std::filesystem::remove(temporary, error);
    }
    catch (const std::exception& error)
    {
        report_failure("write", error.what());
    }
    return false;
}

void R5ShaderCacheDirectory::report_failure(
    const char* action, const std::string& reason) noexcept
{
    if (!report_ || failure_reported_.exchange(true))
        return;
    try
    {
        report_((std::string("Cannot ") + action + " the shader cache: " + reason +
            ". The game continues without it; later failures are not reported.").c_str());
    }
    catch (...)
    {
    }
}
}
