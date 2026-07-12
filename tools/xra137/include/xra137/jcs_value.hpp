#pragma once

#include "xra137/jcs_number.hpp"
#include "xra137/utf8.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <variant>

namespace xra137 {

class CanonicalWriter;

class JcsValue final {
public:
    enum class Kind { null_value, boolean, number, string, array, object };

    class ArrayBuilder;
    class ObjectBuilder;

    JcsValue(const JcsValue&) = default;
    JcsValue(JcsValue&& other) noexcept : node_(other.node_) {}
    JcsValue& operator=(const JcsValue&) = default;
    JcsValue& operator=(JcsValue&& other) noexcept { node_ = other.node_; return *this; }

    [[nodiscard]] static JcsValue null();
    [[nodiscard]] static JcsValue boolean(bool value);
    [[nodiscard]] static Result<JcsValue> number(double value);
    [[nodiscard]] static Result<JcsValue> integer(std::int64_t value);
    [[nodiscard]] static Result<JcsValue> unsigned_integer(std::uint64_t value);
    [[nodiscard]] static Result<JcsValue> string(Utf8String value);
    [[nodiscard]] static Result<JcsValue> string(std::string value);

    [[nodiscard]] Kind kind() const noexcept;

private:
    struct Node;
    explicit JcsValue(std::shared_ptr<const Node> node) : node_(std::move(node)) {}
    std::shared_ptr<const Node> node_;

    friend class CanonicalWriter;
};

struct JcsValue::Node final {
    using Array = std::vector<JcsValue>;
    using Object = std::vector<std::pair<Utf8String, JcsValue>>;
    using Storage = std::variant<std::monostate, bool, double, Utf8String, Array, Object>;

    Kind kind = Kind::null_value;
    Storage storage;
};

class JcsValue::ArrayBuilder final {
public:
    ArrayBuilder() = default;
    ~ArrayBuilder() = default;
    ArrayBuilder(const ArrayBuilder&) = delete;
    ArrayBuilder& operator=(const ArrayBuilder&) = delete;
    ArrayBuilder(ArrayBuilder&& other) noexcept;
    ArrayBuilder& operator=(ArrayBuilder&& other) noexcept;

    [[nodiscard]] Result<void> append(JcsValue value);
    [[nodiscard]] Result<JcsValue> finish();

private:
    bool valid_ = true;
    bool finished_ = false;
    std::vector<JcsValue> values_;
};

class JcsValue::ObjectBuilder final {
public:
    ObjectBuilder() = default;
    ~ObjectBuilder() = default;
    ObjectBuilder(const ObjectBuilder&) = delete;
    ObjectBuilder& operator=(const ObjectBuilder&) = delete;
    ObjectBuilder(ObjectBuilder&& other) noexcept;
    ObjectBuilder& operator=(ObjectBuilder&& other) noexcept;

    [[nodiscard]] Result<void> append(Utf8String key, JcsValue value);
    [[nodiscard]] Result<void> append(std::string key, JcsValue value);
    [[nodiscard]] Result<JcsValue> finish();

private:
    bool valid_ = true;
    bool finished_ = false;
    std::vector<std::pair<Utf8String, JcsValue>> values_;
};

} // namespace xra137
