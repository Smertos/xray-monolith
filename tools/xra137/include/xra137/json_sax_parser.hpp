#pragma once

#include "xra137/jcs_value.hpp"
#include "xra137/json_number_shadow.hpp"

#include <cstddef>
#include <string_view>

namespace xra137 {

struct JsonSaxLimits final {
    JsonNumberShadowLimits number_shadow;
    std::size_t max_depth;
    std::size_t max_nodes;
    std::size_t max_container_entries;
    std::size_t max_decoded_string_bytes;
};

[[nodiscard]] Result<JcsValue> parse_jcs_json(
    std::string_view input, const JsonSaxLimits& limits);

} // namespace xra137
