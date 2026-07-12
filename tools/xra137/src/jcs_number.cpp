#include "xra137/jcs_number.hpp"

#include <ryu/ryu.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

namespace xra137 {
namespace {

static_assert(sizeof(double) == sizeof(std::uint64_t), "JCS requires 64-bit binary64 doubles");
static_assert(std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::radix == 2,
              "JCS requires IEC-559 radix-2 doubles");

bool all_digits(const std::string& text, std::size_t first, std::size_t last) {
    if (first == last) return false;
    for (std::size_t index = first; index < last; ++index) {
        if (text[index] < '0' || text[index] > '9') return false;
    }
    return true;
}

void append_exponent(std::string& result, int exponent) {
    if (exponent < 0) {
        result.push_back('-');
        exponent = -exponent;
    }
    char digits[4];
    std::size_t length = 0;
    do {
        digits[length++] = static_cast<char>('0' + (exponent % 10));
        exponent /= 10;
    } while (exponent != 0);
    while (length != 0U) result.push_back(digits[--length]);
}

} // namespace

Result<std::string> format_jcs_number(double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const std::uint64_t exponent_bits = (bits >> 52U) & 0x7ffU;
    const std::uint64_t fraction_bits = bits & ((std::uint64_t{1} << 52U) - 1U);
    if (exponent_bits == 0x7ffU) {
        return Result<std::string>::failure(make_error(ErrorCode::invalid_number, "non-finite JSON number"));
    }
    if (exponent_bits == 0U && fraction_bits == 0U) {
        return Result<std::string>::success("0");
    }

    char ryu_buffer[25];
    const int ryu_length = d2s_buffered_n(value, ryu_buffer);
    if (ryu_length <= 0 || ryu_length >= static_cast<int>(sizeof(ryu_buffer))) {
        return Result<std::string>::failure(make_error(ErrorCode::internal_error, "invalid Ryu output length"));
    }
    const std::string raw(ryu_buffer, static_cast<std::size_t>(ryu_length));
    std::size_t cursor = 0;
    bool negative = false;
    if (raw[cursor] == '-') {
        negative = true;
        ++cursor;
    }
    const std::size_t significand_begin = cursor;
    while (cursor < raw.size() && raw[cursor] >= '0' && raw[cursor] <= '9') ++cursor;
    if (cursor == significand_begin) {
        return Result<std::string>::failure(make_error(ErrorCode::internal_error, "invalid Ryu significand"));
    }
    std::string digits = raw.substr(significand_begin, cursor - significand_begin);
    if (cursor < raw.size() && raw[cursor] == '.') {
        const std::size_t fraction_begin = ++cursor;
        while (cursor < raw.size() && raw[cursor] >= '0' && raw[cursor] <= '9') ++cursor;
        if (!all_digits(raw, fraction_begin, cursor)) {
            return Result<std::string>::failure(make_error(ErrorCode::internal_error, "invalid Ryu fraction"));
        }
        digits += raw.substr(fraction_begin, cursor - fraction_begin);
    }
    if (cursor == raw.size() || (raw[cursor] != 'E' && raw[cursor] != 'e')) {
        return Result<std::string>::failure(make_error(ErrorCode::internal_error, "Ryu output lacks exponent"));
    }
    ++cursor;
    bool exponent_negative = false;
    if (cursor < raw.size() && (raw[cursor] == '+' || raw[cursor] == '-')) {
        exponent_negative = raw[cursor] == '-';
        ++cursor;
    }
    const std::size_t exponent_begin = cursor;
    while (cursor < raw.size() && raw[cursor] >= '0' && raw[cursor] <= '9') ++cursor;
    if (cursor != raw.size() || !all_digits(raw, exponent_begin, cursor)) {
        return Result<std::string>::failure(make_error(ErrorCode::internal_error, "invalid Ryu exponent"));
    }
    int exponent = 0;
    for (std::size_t index = exponent_begin; index < raw.size(); ++index) {
        if (exponent > 400) return Result<std::string>::failure(make_error(ErrorCode::internal_error, "Ryu exponent range"));
        exponent = exponent * 10 + (raw[index] - '0');
    }
    if (exponent_negative) exponent = -exponent;
    if (digits.empty() || digits.front() == '0') {
        return Result<std::string>::failure(make_error(ErrorCode::internal_error, "non-normalized Ryu significand"));
    }

    std::string result;
    if (negative) result.push_back('-');
    if (exponent >= -6 && exponent <= 20) {
        const int decimal_position = exponent + 1;
        if (decimal_position <= 0) {
            result += "0.";
            result.append(static_cast<std::size_t>(-decimal_position), '0');
            result += digits;
        } else if (decimal_position >= static_cast<int>(digits.size())) {
            result += digits;
            result.append(static_cast<std::size_t>(decimal_position - static_cast<int>(digits.size())), '0');
        } else {
            result.append(digits.data(), static_cast<std::size_t>(decimal_position));
            result.push_back('.');
            result.append(digits.data() + decimal_position, digits.size() - static_cast<std::size_t>(decimal_position));
        }
    } else {
        result.push_back(digits.front());
        if (digits.size() > 1U) {
            result.push_back('.');
            result.append(digits.data() + 1, digits.size() - 1U);
        }
        result.push_back('e');
        if (exponent >= 0) result.push_back('+');
        append_exponent(result, exponent);
    }
    return Result<std::string>::success(std::move(result));
}

} // namespace xra137
