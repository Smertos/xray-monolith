#pragma once

#include <string>
#include <string_view>

namespace xray
{
namespace input
{
// Converts an entire UTF-8 commit or nothing. Invalid UTF-8, embedded NUL, or
// any code point outside Windows-1251 leaves output unchanged and returns false.
bool utf8_to_cp1251(std::string_view utf8, std::string& output);
} // namespace input
} // namespace xray
