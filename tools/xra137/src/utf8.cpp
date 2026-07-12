#include "xra137/utf8.hpp"

#include <utility>

namespace xra137 {
namespace {

template <typename Visitor>
bool decode_utf8(std::string_view bytes, Visitor&& visitor) {
    for (std::size_t index = 0; index < bytes.size();) {
        const auto first = static_cast<std::uint8_t>(bytes[index]);
        std::uint32_t scalar = 0;
        std::size_t width = 0;
        if (first <= 0x7fU) {
            scalar = first;
            width = 1;
        } else if (first >= 0xc2U && first <= 0xdfU) {
            scalar = first & 0x1fU;
            width = 2;
        } else if (first >= 0xe0U && first <= 0xefU) {
            scalar = first & 0x0fU;
            width = 3;
        } else if (first >= 0xf0U && first <= 0xf4U) {
            scalar = first & 0x07U;
            width = 4;
        } else {
            return false;
        }
        if (width > bytes.size() - index) {
            return false;
        }
        for (std::size_t offset = 1; offset < width; ++offset) {
            const auto continuation = static_cast<std::uint8_t>(bytes[index + offset]);
            if ((continuation & 0xc0U) != 0x80U) {
                return false;
            }
            scalar = (scalar << 6U) | (continuation & 0x3fU);
        }
        if ((width == 2 && scalar < 0x80U) ||
            (width == 3 && scalar < 0x800U) ||
            (width == 4 && scalar < 0x10000U) ||
            (scalar >= 0xd800U && scalar <= 0xdfffU) || scalar > 0x10ffffU) {
            return false;
        }
        visitor(scalar);
        index += width;
    }
    return true;
}

} // namespace

Result<Utf8String> Utf8String::from(std::string value) {
    if (!decode_utf8(value, [](std::uint32_t) {})) {
        return Result<Utf8String>::failure(make_error(ErrorCode::invalid_utf8, "invalid UTF-8"));
    }
    return Result<Utf8String>::success(Utf8String(std::move(value)));
}

std::vector<std::uint32_t> Utf8String::unicode_scalars() const {
    std::vector<std::uint32_t> result;
    decode_utf8(bytes_, [&result](std::uint32_t scalar) { result.push_back(scalar); });
    return result;
}

std::vector<std::uint16_t> Utf8String::utf16_code_units() const {
    std::vector<std::uint16_t> result;
    decode_utf8(bytes_, [&result](std::uint32_t scalar) {
        if (scalar <= 0xffffU) {
            result.push_back(static_cast<std::uint16_t>(scalar));
        } else {
            scalar -= 0x10000U;
            result.push_back(static_cast<std::uint16_t>(0xd800U + (scalar >> 10U)));
            result.push_back(static_cast<std::uint16_t>(0xdc00U + (scalar & 0x3ffU)));
        }
    });
    return result;
}

bool utf16_less(const Utf8String& left, const Utf8String& right) {
    const auto left_units = left.utf16_code_units();
    const auto right_units = right.utf16_code_units();
    return left_units < right_units;
}

} // namespace xra137
