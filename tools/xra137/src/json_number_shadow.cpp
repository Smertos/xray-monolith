#include "xra137/json_number_shadow.hpp"

#include <fast_float.h>

#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <system_error>
#include <utility>

namespace xra137 {
namespace {

static_assert(sizeof(double) == sizeof(std::uint64_t), "JSON number shadow requires binary64 doubles");
static_assert(std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::radix == 2,
              "JSON number shadow requires IEC-559 radix-2 doubles");

struct NumberSpan final {
    std::size_t end;
    JsonNumberLexicalFlags flags;
};

[[nodiscard]] bool is_ascii_digit(char byte) noexcept {
    return byte >= '0' && byte <= '9';
}

[[nodiscard]] bool is_exponent_marker(char byte) noexcept {
    return byte == 'e' || byte == 'E';
}

[[nodiscard]] bool is_sign(char byte) noexcept {
    return byte == '+' || byte == '-';
}

// This is the RFC 8259 number DFA.  The returned end is the last accepting
// state, so malformed fraction/exponent suffixes do not consume their marker.
[[nodiscard]] bool scan_number(std::string_view input, std::size_t start, NumberSpan& span) noexcept {
    const std::size_t size = input.size();
    std::size_t cursor = start;
    bool negative = false;

    if (input[cursor] == '-') {
        negative = true;
        ++cursor;
        if (cursor >= size || !is_ascii_digit(input[cursor])) return false;
    }

    if (input[cursor] == '0') {
        ++cursor;
    } else if (input[cursor] >= '1' && input[cursor] <= '9') {
        do {
            ++cursor;
        } while (cursor < size && is_ascii_digit(input[cursor]));
    } else {
        return false;
    }

    std::size_t end = cursor;
    bool has_fraction = false;
    bool has_exponent = false;

    if (cursor < size && input[cursor] == '.') {
        ++cursor;
        if (cursor < size && is_ascii_digit(input[cursor])) {
            has_fraction = true;
            do {
                ++cursor;
            } while (cursor < size && is_ascii_digit(input[cursor]));
            end = cursor;
        } else {
            span = NumberSpan{end, JsonNumberLexicalFlags{negative, false, false, false}};
            return true;
        }
    }

    if (cursor < size && is_exponent_marker(input[cursor])) {
        ++cursor;
        if (cursor < size && is_sign(input[cursor])) ++cursor;
        if (cursor < size && is_ascii_digit(input[cursor])) {
            has_exponent = true;
            do {
                ++cursor;
            } while (cursor < size && is_ascii_digit(input[cursor]));
            end = cursor;
        } else {
            span = NumberSpan{end, JsonNumberLexicalFlags{negative, has_fraction, false, false}};
            return true;
        }
    }

    span = NumberSpan{end, JsonNumberLexicalFlags{negative, has_fraction, has_exponent, false}};
    return true;
}

[[nodiscard]] Result<JsonNumberShadow> failure(ErrorCode code, const char* message) {
    return Result<JsonNumberShadow>::failure(make_error(code, message));
}

} // namespace

Result<JsonNumberShadow> make_json_number_shadow(
    std::string_view input, const JsonNumberShadowLimits& limits) {
    if (input.size() > limits.max_input_bytes) {
        return failure(ErrorCode::resource_limit_exceeded, "JSON input exceeds configured byte limit");
    }
    if (input.size() >= 3U && static_cast<unsigned char>(input[0]) == 0xefU &&
        static_cast<unsigned char>(input[1]) == 0xbbU && static_cast<unsigned char>(input[2]) == 0xbfU) {
        return failure(ErrorCode::invalid_json, "UTF-8 BOM is not allowed at JSON input start");
    }
    for (char byte : input) {
        if (byte == '\0') return failure(ErrorCode::invalid_json, "raw NUL is not allowed in JSON input");
    }

    std::string shadow(input);
    std::vector<JsonNumberRecord> records;
    bool conversion_guard_checked = false;
    bool in_string = false;
    bool escaped = false;
    std::size_t cursor = 0;

    while (cursor < input.size()) {
        const char byte = input[cursor];
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (byte == '\\') {
                escaped = true;
            } else if (byte == '"') {
                in_string = false;
            }
            ++cursor;
            continue;
        }
        if (byte == '"') {
            in_string = true;
            ++cursor;
            continue;
        }

        if (byte != '-' && !is_ascii_digit(byte)) {
            ++cursor;
            continue;
        }

        NumberSpan span{};
        if (!scan_number(input, cursor, span)) {
            ++cursor;
            continue;
        }

        if (span.end <= cursor || span.end > input.size()) {
            return failure(ErrorCode::internal_error, "JSON number scanner produced an invalid span");
        }
        const std::size_t token_length = span.end - cursor;
        if (token_length > limits.max_number_token_bytes) {
            return failure(ErrorCode::resource_limit_exceeded, "JSON number exceeds configured token byte limit");
        }
        if (records.size() >= limits.max_number_tokens) {
            return failure(ErrorCode::resource_limit_exceeded, "JSON number count exceeds configured token limit");
        }

        if (!conversion_guard_checked) {
            if (std::fegetround() != FE_TONEAREST) {
                return failure(ErrorCode::invalid_state, "floating-point rounding mode is not FE_TONEAREST");
            }
            conversion_guard_checked = true;
        }

        double value = 0.0;
        const char* first = input.data() + cursor;
        const char* last = input.data() + span.end;
        const fast_float::from_chars_result parsed =
            fast_float::from_chars(first, last, value, fast_float::chars_format::json);
        if (parsed.ptr != last) {
            return failure(ErrorCode::invalid_number, "JSON number conversion did not consume the token");
        }
        if (parsed.ec == std::errc::result_out_of_range) {
            if (!std::isfinite(value) || value != 0.0) {
                return failure(ErrorCode::invalid_number, "JSON number conversion is out of range");
            }
            span.flags.underflowed_to_zero = true;
        } else if (parsed.ec != std::errc()) {
            return failure(ErrorCode::invalid_number, "JSON number conversion failed");
        } else if (!std::isfinite(value)) {
            return failure(ErrorCode::invalid_number, "JSON number conversion produced a non-finite value");
        }

        std::uint64_t bits = 0;
        if (value == 0.0) {
            value = 0.0;
        } else {
            std::memcpy(&bits, &value, sizeof(bits));
        }

        shadow[cursor] = '0';
        std::size_t fill = cursor;
        ++fill;
        while (fill < span.end) {
            shadow[fill] = ' ';
            ++fill;
        }
        records.push_back(JsonNumberRecord(value, bits, cursor, token_length, span.flags));
        cursor = span.end;
    }

    return Result<JsonNumberShadow>::success(JsonNumberShadow(std::move(shadow), std::move(records)));
}

} // namespace xra137
