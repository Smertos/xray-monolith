#pragma once

#include "xra137/result.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xra137 {

class JsonNumberShadow;

struct JsonNumberShadowLimits final {
    std::size_t max_input_bytes;
    std::size_t max_number_tokens;
    std::size_t max_number_token_bytes;
};

struct JsonNumberLexicalFlags final {
    bool negative;
    bool has_fraction;
    bool has_exponent;
    bool underflowed_to_zero;
};

class JsonNumberRecord final {
public:
    [[nodiscard]] double value() const noexcept { return value_; }
    [[nodiscard]] std::uint64_t binary64_bits() const noexcept { return binary64_bits_; }
    [[nodiscard]] std::size_t offset() const noexcept { return offset_; }
    [[nodiscard]] std::size_t length() const noexcept { return length_; }
    [[nodiscard]] JsonNumberLexicalFlags flags() const noexcept { return flags_; }

private:
    JsonNumberRecord(double value, std::uint64_t binary64_bits, std::size_t offset,
                     std::size_t length, JsonNumberLexicalFlags flags)
        : value_(value), binary64_bits_(binary64_bits), offset_(offset), length_(length), flags_(flags) {}

    double value_;
    std::uint64_t binary64_bits_;
    std::size_t offset_;
    std::size_t length_;
    JsonNumberLexicalFlags flags_;

    friend Result<JsonNumberShadow> make_json_number_shadow(
        std::string_view input, const JsonNumberShadowLimits& limits);
};

class JsonNumberShadow final {
public:
    [[nodiscard]] std::string_view bytes() const noexcept { return shadow_; }
    [[nodiscard]] const std::vector<JsonNumberRecord>& numbers() const noexcept { return numbers_; }

private:
    JsonNumberShadow(std::string shadow, std::vector<JsonNumberRecord> numbers)
        : shadow_(std::move(shadow)), numbers_(std::move(numbers)) {}

    std::string shadow_;
    std::vector<JsonNumberRecord> numbers_;

    friend Result<JsonNumberShadow> make_json_number_shadow(
        std::string_view input, const JsonNumberShadowLimits& limits);
};

[[nodiscard]] Result<JsonNumberShadow> make_json_number_shadow(
    std::string_view input, const JsonNumberShadowLimits& limits);

} // namespace xra137
