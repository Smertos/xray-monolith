#pragma once

#include "xra137/result.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xra137 {

class Utf8String final {
public:
    Utf8String(const Utf8String&) = default;
    Utf8String(Utf8String&&) noexcept = default;
    Utf8String& operator=(const Utf8String&) = default;
    Utf8String& operator=(Utf8String&&) noexcept = default;

    [[nodiscard]] static Result<Utf8String> from(std::string value);
    [[nodiscard]] std::string_view bytes() const noexcept { return bytes_; }
    [[nodiscard]] std::vector<std::uint32_t> unicode_scalars() const;
    [[nodiscard]] std::vector<std::uint16_t> utf16_code_units() const;

    friend bool operator==(const Utf8String& left, const Utf8String& right) noexcept {
        return left.bytes_ == right.bytes_;
    }
    friend bool operator!=(const Utf8String& left, const Utf8String& right) noexcept { return !(left == right); }

private:
    explicit Utf8String(std::string value) : bytes_(std::move(value)) {}
    std::string bytes_;
};

[[nodiscard]] bool utf16_less(const Utf8String& left, const Utf8String& right);

} // namespace xra137
