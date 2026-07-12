#pragma once

#include "xra137/result.hpp"

#include <string>

namespace xra137 {

[[nodiscard]] Result<std::string> format_jcs_number(double value);

} // namespace xra137
