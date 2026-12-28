#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/vulkan.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.r5.pure3;
import xr.r52;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5RenderGraphVfs.h"

#include "R5RenderGraphRuntime.h"
#endif

#include <algorithm>
#include <string>

namespace xray::render::r5
{
bool read_r5_render_graph_vfs(void*, std::string_view path, std::vector<std::byte>& bytes)
{
    bytes.clear();
    if (!r5_render_graph_vfs_path_is_safe(path))
        return false;

    std::string vfs_path(path);
    std::replace(vfs_path.begin(), vfs_path.end(), '/', '\\');
    IReader* reader = FS.r_open("$game_shaders$", vfs_path.c_str());
    if (!reader)
        return false;

    const auto* begin = static_cast<const std::byte*>(reader->pointer());
    bytes.assign(begin, begin + reader->length());
    FS.r_close(reader);
    return true;
}
} // namespace xray::render::r5
