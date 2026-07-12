#include "xra137/json_sax_parser.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace xra137 {
namespace {

using Json = nlohmann::json;

class StrictJcsSax final : public nlohmann::json_sax<Json> {
public:
    StrictJcsSax(const std::vector<JsonNumberRecord>& numbers, const JsonSaxLimits& limits)
        : numbers_(numbers), limits_(limits) {}

    bool null() override {
        return scalar(JcsValue::null());
    }

    bool boolean(bool value) override {
        return scalar(JcsValue::boolean(value));
    }

    bool number_integer(Json::number_integer_t) override {
        return fail(ErrorCode::internal_error, "unexpected signed number callback");
    }

    bool number_unsigned(Json::number_unsigned_t value) override {
        if (value != 0U) {
            return fail(ErrorCode::internal_error, "unexpected nonzero number callback");
        }
        if (!begin_node()) return false;
        if (number_cursor_ >= numbers_.size()) {
            return fail(ErrorCode::internal_error, "JSON number shadow queue underflow");
        }

        Result<JcsValue> number = JcsValue::number(numbers_[number_cursor_].value());
        ++number_cursor_;
        if (!number) return fail(std::move(number).error());
        return append_value(std::move(number).value());
    }

    bool number_float(Json::number_float_t, const Json::string_t&) override {
        return fail(ErrorCode::internal_error, "unexpected floating-point callback");
    }

    bool string(Json::string_t& value) override {
        if (!begin_node()) return false;
        if (!consume_decoded_bytes(value.size())) return false;

        Result<Utf8String> decoded = Utf8String::from(std::move(value));
        if (!decoded) return fail(std::move(decoded).error());
        Result<JcsValue> string_value = JcsValue::string(std::move(decoded).value());
        if (!string_value) return fail(std::move(string_value).error());
        return append_value(std::move(string_value).value());
    }

    bool binary(Json::binary_t&) override {
        return fail(ErrorCode::internal_error, "unexpected binary callback");
    }

    bool start_object(std::size_t) override {
        if (!begin_node()) return false;
        frames_.emplace_back(ObjectFrame{});
        return true;
    }

    bool key(Json::string_t& value) override {
        ObjectFrame* object = current_object();
        if (object == nullptr || object->pending_key.has_value()) {
            return fail(ErrorCode::internal_error, "unexpected object key callback");
        }
        if (!consume_decoded_bytes(value.size())) return false;

        Result<Utf8String> decoded = Utf8String::from(std::move(value));
        if (!decoded) return fail(std::move(decoded).error());
        Utf8String key_value = std::move(decoded).value();
        for (const Utf8String& seen : object->seen_keys) {
            if (seen == key_value) {
                return fail(ErrorCode::duplicate_object_key, "duplicate decoded object key");
            }
        }
        object->seen_keys.push_back(key_value);
        object->pending_key.emplace(std::move(key_value));
        return true;
    }

    bool end_object() override {
        ObjectFrame* object = current_object();
        if (object == nullptr || object->pending_key.has_value()) {
            return fail(ErrorCode::internal_error, "unfinished object frame");
        }

        Result<JcsValue> value = object->builder.finish();
        if (!value) return fail(std::move(value).error());
        frames_.pop_back();
        return append_value(std::move(value).value());
    }

    bool start_array(std::size_t) override {
        if (!begin_node()) return false;
        frames_.emplace_back(ArrayFrame{});
        return true;
    }

    bool end_array() override {
        ArrayFrame* array = current_array();
        if (array == nullptr) {
            return fail(ErrorCode::internal_error, "unexpected array end callback");
        }

        Result<JcsValue> value = array->builder.finish();
        if (!value) return fail(std::move(value).error());
        frames_.pop_back();
        return append_value(std::move(value).value());
    }

    bool parse_error(std::size_t, const Json::string_t&,
                     const nlohmann::detail::exception&) override {
        return fail(ErrorCode::invalid_json, "invalid JSON syntax");
    }

    [[nodiscard]] Result<JcsValue> finish(bool parsed) {
        if (error_) return Result<JcsValue>::failure(std::move(*error_));
        if (!parsed) {
            return Result<JcsValue>::failure(
                make_error(ErrorCode::invalid_json, "JSON SAX parse did not complete"));
        }
        if (!frames_.empty() || !root_.has_value()) {
            return Result<JcsValue>::failure(
                make_error(ErrorCode::internal_error, "JSON SAX parse left unfinished state"));
        }
        if (number_cursor_ != numbers_.size()) {
            return Result<JcsValue>::failure(
                make_error(ErrorCode::internal_error, "JSON number shadow queue overflow"));
        }
        return Result<JcsValue>::success(std::move(*root_));
    }

private:
    struct ArrayFrame final {
        JcsValue::ArrayBuilder builder;
        std::size_t entries = 0;
    };

    struct ObjectFrame final {
        JcsValue::ObjectBuilder builder;
        std::vector<Utf8String> seen_keys;
        std::optional<Utf8String> pending_key;
        std::size_t entries = 0;
    };

    using Frame = std::variant<ArrayFrame, ObjectFrame>;

    bool scalar(JcsValue value) {
        if (!begin_node()) return false;
        return append_value(std::move(value));
    }

    bool begin_node() {
        if (error_) return false;
        // The next node is one level below all currently open containers; the
        // root therefore has depth one.  Comparing before addition also keeps
        // this limit check free of size_t wraparound.
        if (frames_.size() >= limits_.max_depth) {
            return fail(ErrorCode::resource_limit_exceeded, "JSON depth limit exceeded");
        }
        if (nodes_ >= limits_.max_nodes) {
            return fail(ErrorCode::resource_limit_exceeded, "JSON node limit exceeded");
        }
        ++nodes_;
        return true;
    }

    bool consume_decoded_bytes(std::size_t count) {
        if (count > limits_.max_decoded_string_bytes - decoded_string_bytes_) {
            return fail(ErrorCode::resource_limit_exceeded,
                        "decoded JSON string byte limit exceeded");
        }
        decoded_string_bytes_ += count;
        return true;
    }

    bool append_value(JcsValue value) {
        if (frames_.empty()) {
            if (root_.has_value()) {
                return fail(ErrorCode::internal_error, "multiple JSON roots");
            }
            root_.emplace(std::move(value));
            return true;
        }

        if (ArrayFrame* array = std::get_if<ArrayFrame>(&frames_.back())) {
            if (array->entries >= limits_.max_container_entries) {
                return fail(ErrorCode::resource_limit_exceeded,
                            "JSON container entry limit exceeded");
            }
            Result<void> appended = array->builder.append(std::move(value));
            if (!appended) return fail(std::move(appended).error());
            ++array->entries;
            return true;
        }

        ObjectFrame& object = std::get<ObjectFrame>(frames_.back());
        if (!object.pending_key.has_value()) {
            return fail(ErrorCode::internal_error, "object value has no pending key");
        }
        if (object.entries >= limits_.max_container_entries) {
            return fail(ErrorCode::resource_limit_exceeded,
                        "JSON container entry limit exceeded");
        }
        Utf8String key_value = std::move(*object.pending_key);
        object.pending_key.reset();
        Result<void> appended = object.builder.append(std::move(key_value), std::move(value));
        if (!appended) return fail(std::move(appended).error());
        ++object.entries;
        return true;
    }

    [[nodiscard]] ArrayFrame* current_array() noexcept {
        if (frames_.empty()) return nullptr;
        return std::get_if<ArrayFrame>(&frames_.back());
    }

    [[nodiscard]] ObjectFrame* current_object() noexcept {
        if (frames_.empty()) return nullptr;
        return std::get_if<ObjectFrame>(&frames_.back());
    }

    bool fail(ErrorCode code, const char* message) {
        return fail(make_error(code, message));
    }

    bool fail(Error error) {
        if (!error_) error_.emplace(std::move(error));
        return false;
    }

    const std::vector<JsonNumberRecord>& numbers_;
    const JsonSaxLimits& limits_;
    std::vector<Frame> frames_;
    std::optional<JcsValue> root_;
    std::optional<Error> error_;
    std::size_t number_cursor_ = 0;
    std::size_t nodes_ = 0;
    std::size_t decoded_string_bytes_ = 0;
};

} // namespace

Result<JcsValue> parse_jcs_json(std::string_view input, const JsonSaxLimits& limits) {
    Result<JsonNumberShadow> shadow = make_json_number_shadow(input, limits.number_shadow);
    if (!shadow) return Result<JcsValue>::failure(std::move(shadow).error());

    JsonNumberShadow prepared = std::move(shadow).value();
    StrictJcsSax sax(prepared.numbers(), limits);
    const std::string_view bytes = prepared.bytes();
    const bool parsed = Json::sax_parse(
        bytes.data(), bytes.data() + bytes.size(), &sax,
        Json::input_format_t::json, true, false);
    return sax.finish(parsed);
}

} // namespace xra137
