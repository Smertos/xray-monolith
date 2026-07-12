#include "xra137/jcs_value.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace xra137 {
namespace {

bool binary64_exact(std::uint64_t magnitude) {
    constexpr std::uint64_t k_exact_limit = std::uint64_t{1} << 53U;
    if (magnitude <= k_exact_limit) return true;
    unsigned highest_bit = 0;
    for (std::uint64_t copy = magnitude; copy > 1U; copy >>= 1U) ++highest_bit;
    const unsigned discarded_bits = highest_bit - 52U;
    const std::uint64_t mask = (std::uint64_t{1} << discarded_bits) - 1U;
    return (magnitude & mask) == 0U;
}

} // namespace

JcsValue JcsValue::null() {
    auto node = std::make_shared<Node>();
    node->kind = Kind::null_value;
    node->storage = std::monostate{};
    return JcsValue(std::move(node));
}

JcsValue JcsValue::boolean(bool value) {
    auto node = std::make_shared<Node>();
    node->kind = Kind::boolean;
    node->storage = value;
    return JcsValue(std::move(node));
}

Result<JcsValue> JcsValue::number(double value) {
    const auto formatted = format_jcs_number(value);
    if (!formatted) return Result<JcsValue>::failure(formatted.error());
    auto node = std::make_shared<Node>();
    node->kind = Kind::number;
    node->storage = value;
    return Result<JcsValue>::success(JcsValue(std::move(node)));
}

Result<JcsValue> JcsValue::integer(std::int64_t value) {
    const std::uint64_t magnitude = value < 0
        ? static_cast<std::uint64_t>(-(value + 1)) + 1U
        : static_cast<std::uint64_t>(value);
    if (!binary64_exact(magnitude)) {
        return Result<JcsValue>::failure(make_error(ErrorCode::invalid_number, "integer is not exactly binary64 representable"));
    }
    return number(static_cast<double>(value));
}

Result<JcsValue> JcsValue::unsigned_integer(std::uint64_t value) {
    if (!binary64_exact(value)) {
        return Result<JcsValue>::failure(make_error(ErrorCode::invalid_number, "integer is not exactly binary64 representable"));
    }
    return number(static_cast<double>(value));
}

Result<JcsValue> JcsValue::string(Utf8String value) {
    auto node = std::make_shared<Node>();
    node->kind = Kind::string;
    node->storage = std::move(value);
    return Result<JcsValue>::success(JcsValue(std::move(node)));
}

Result<JcsValue> JcsValue::string(std::string value) {
    const auto utf8 = Utf8String::from(std::move(value));
    if (!utf8) return Result<JcsValue>::failure(utf8.error());
    return string(std::move(utf8).value());
}

JcsValue::Kind JcsValue::kind() const noexcept { return node_->kind; }

JcsValue::ArrayBuilder::ArrayBuilder(ArrayBuilder&& other) noexcept
    : valid_(other.valid_), finished_(other.finished_), values_(std::move(other.values_)) {
    other.valid_ = false;
    other.finished_ = true;
}

JcsValue::ArrayBuilder& JcsValue::ArrayBuilder::operator=(ArrayBuilder&& other) noexcept {
    if (this != &other) {
        valid_ = other.valid_;
        finished_ = other.finished_;
        values_ = std::move(other.values_);
        other.valid_ = false;
        other.finished_ = true;
    }
    return *this;
}

Result<void> JcsValue::ArrayBuilder::append(JcsValue value) {
    if (!valid_ || finished_) return Result<void>::failure(make_error(ErrorCode::invalid_state, "array builder is no longer usable"));
    values_.push_back(std::move(value));
    return Result<void>::success();
}

Result<JcsValue> JcsValue::ArrayBuilder::finish() {
    if (!valid_ || finished_) return Result<JcsValue>::failure(make_error(ErrorCode::invalid_state, "array builder is no longer usable"));
    finished_ = true;
    auto node = std::make_shared<Node>();
    node->kind = Kind::array;
    node->storage = std::move(values_);
    return Result<JcsValue>::success(JcsValue(std::move(node)));
}

JcsValue::ObjectBuilder::ObjectBuilder(ObjectBuilder&& other) noexcept
    : valid_(other.valid_), finished_(other.finished_), values_(std::move(other.values_)) {
    other.valid_ = false;
    other.finished_ = true;
}

JcsValue::ObjectBuilder& JcsValue::ObjectBuilder::operator=(ObjectBuilder&& other) noexcept {
    if (this != &other) {
        valid_ = other.valid_;
        finished_ = other.finished_;
        values_ = std::move(other.values_);
        other.valid_ = false;
        other.finished_ = true;
    }
    return *this;
}

Result<void> JcsValue::ObjectBuilder::append(Utf8String key, JcsValue value) {
    if (!valid_ || finished_) return Result<void>::failure(make_error(ErrorCode::invalid_state, "object builder is no longer usable"));
    for (const auto& existing : values_) {
        if (existing.first == key) {
            return Result<void>::failure(make_error(ErrorCode::duplicate_object_key, "duplicate object key"));
        }
    }
    values_.emplace_back(std::move(key), std::move(value));
    return Result<void>::success();
}

Result<void> JcsValue::ObjectBuilder::append(std::string key, JcsValue value) {
    const auto utf8 = Utf8String::from(std::move(key));
    if (!utf8) return Result<void>::failure(utf8.error());
    return append(std::move(utf8).value(), std::move(value));
}

Result<JcsValue> JcsValue::ObjectBuilder::finish() {
    if (!valid_ || finished_) return Result<JcsValue>::failure(make_error(ErrorCode::invalid_state, "object builder is no longer usable"));
    finished_ = true;
    std::sort(values_.begin(), values_.end(), [](const auto& left, const auto& right) {
        return utf16_less(left.first, right.first);
    });
    auto node = std::make_shared<Node>();
    node->kind = Kind::object;
    node->storage = std::move(values_);
    return Result<JcsValue>::success(JcsValue(std::move(node)));
}

} // namespace xra137
