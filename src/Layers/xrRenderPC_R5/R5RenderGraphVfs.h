#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
bool read_r5_render_graph_vfs(void* context, std::string_view path, std::vector<std::byte>& bytes);
} // namespace xray::render::r5
