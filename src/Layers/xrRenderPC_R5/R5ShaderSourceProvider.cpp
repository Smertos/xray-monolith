#ifdef XR_MODULES
#include <locale.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure2;
#endif
#ifndef XR_MODULES
#include "R5ShaderSourceProvider.h"
#include "R5ShaderProgram.h"
#endif

#include <algorithm>

namespace xray::render::r5
{
namespace
{
std::string canonical_relative_path(std::string_view identity)
{
    std::string result(identity);
    std::replace(result.begin(), result.end(), '\\', '/');
    while (result.starts_with("./"))
        result.erase(0, 2);

    if (result.empty() || result.starts_with('/') || result == ".." ||
        result.starts_with("../") || result.find("/../") != std::string::npos)
    {
        return {};
    }
    return result;
}
}

R5ShaderSourceProvider::R5ShaderSourceProvider(
    R5ShaderReadCallback read, void* context) noexcept
    : read_(read), context_(context)
{
}

bool R5ShaderSourceProvider::load_stage(std::string_view shader_name,
    R5ShaderStage stage, std::vector<std::byte>& bytes)
{
    last_attempts_.clear();
    bytes.clear();

    const std::string canonical_name = canonical_relative_path(shader_name);
    if (canonical_name.empty())
        return false;

    std::string path = "r3/";
    path += canonical_name;
    path += r5_shader_stage_suffix(stage);
    return try_path(std::move(path), bytes);
}

bool R5ShaderSourceProvider::load(
    std::string_view identity, std::vector<std::byte>& bytes)
{
    last_attempts_.clear();
    bytes.clear();

    const std::string canonical_name = canonical_relative_path(identity);
    if (canonical_name.empty())
        return false;

    if (try_path("r5/" + canonical_name, bytes))
        return true;
    if (try_path("r3/" + canonical_name, bytes))
        return true;
    return try_path(canonical_name, bytes);
}

const std::vector<std::string>& R5ShaderSourceProvider::last_attempts() const noexcept
{
    return last_attempts_;
}

bool R5ShaderSourceProvider::try_path(
    std::string path, std::vector<std::byte>& bytes)
{
    last_attempts_.push_back(path);
    return read_ && read_(context_, path, bytes);
}
}
