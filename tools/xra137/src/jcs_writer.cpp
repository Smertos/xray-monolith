#include "xra137/jcs_writer.hpp"

#include <limits>
#include <string>
#include <utility>
#include <variant>

namespace xra137 {

Result<void> CanonicalWriter::write_escaped(const Utf8String& value) {
    const auto opening = write_bytes("\"", 1U);
    if (!opening) return opening;
    for (const std::uint32_t scalar : value.unicode_scalars()) {
        switch (scalar) {
        case '"': { const auto result = write_bytes("\\\"", 2U); if (!result) return result; break; }
        case '\\': { const auto result = write_bytes("\\\\", 2U); if (!result) return result; break; }
        case '\b': { const auto result = write_bytes("\\b", 2U); if (!result) return result; break; }
        case '\t': { const auto result = write_bytes("\\t", 2U); if (!result) return result; break; }
        case '\n': { const auto result = write_bytes("\\n", 2U); if (!result) return result; break; }
        case '\f': { const auto result = write_bytes("\\f", 2U); if (!result) return result; break; }
        case '\r': { const auto result = write_bytes("\\r", 2U); if (!result) return result; break; }
        default:
            if (scalar <= 0x1fU) {
                static constexpr char hex[] = "0123456789abcdef";
                const char escaped[] = {'\\', 'u', '0', '0', hex[scalar >> 4U], hex[scalar & 0x0fU]};
                const auto result = write_bytes(escaped, sizeof(escaped));
                if (!result) return result;
            } else {
                char encoded[4];
                std::size_t length = 0;
                if (scalar <= 0x7fU) {
                    encoded[length++] = static_cast<char>(scalar);
                } else if (scalar <= 0x7ffU) {
                    encoded[length++] = static_cast<char>(0xc0U | (scalar >> 6U));
                    encoded[length++] = static_cast<char>(0x80U | (scalar & 0x3fU));
                } else if (scalar <= 0xffffU) {
                    encoded[length++] = static_cast<char>(0xe0U | (scalar >> 12U));
                    encoded[length++] = static_cast<char>(0x80U | ((scalar >> 6U) & 0x3fU));
                    encoded[length++] = static_cast<char>(0x80U | (scalar & 0x3fU));
                } else {
                    encoded[length++] = static_cast<char>(0xf0U | (scalar >> 18U));
                    encoded[length++] = static_cast<char>(0x80U | ((scalar >> 12U) & 0x3fU));
                    encoded[length++] = static_cast<char>(0x80U | ((scalar >> 6U) & 0x3fU));
                    encoded[length++] = static_cast<char>(0x80U | (scalar & 0x3fU));
                }
                const auto result = write_bytes(encoded, length);
                if (!result) return result;
            }
            break;
        }
    }
    return write_bytes("\"", 1U);
}

Result<void> CanonicalWriter::write_byte(char byte) {
    return write_bytes(&byte, 1U);
}

Result<void> CanonicalWriter::write_bytes(const char* bytes, std::size_t count) {
    if (failed_) return Result<void>::failure(first_error_);
    if (count > (std::numeric_limits<std::size_t>::max)() - byte_count_) {
        first_error_ = make_error(ErrorCode::size_overflow, "canonical output exceeds size_t");
        failed_ = true;
        return Result<void>::failure(first_error_);
    }
    const auto accepted = sink_.write(reinterpret_cast<const std::uint8_t*>(bytes), count);
    if (!accepted) {
        first_error_ = accepted.error();
        failed_ = true;
        return Result<void>::failure(first_error_);
    }
    const auto hashed = hasher_.update(reinterpret_cast<const std::uint8_t*>(bytes), count);
    if (!hashed) {
        first_error_ = hashed.error();
        failed_ = true;
        return Result<void>::failure(first_error_);
    }
    byte_count_ += count;
    return Result<void>::success();
}

Result<void> CanonicalWriter::write_value(const JcsValue& value) {
    switch (value.node_->kind) {
    case JcsValue::Kind::null_value:
        return write_bytes("null", 4U);
    case JcsValue::Kind::boolean:
        return write_bytes(std::get<bool>(value.node_->storage) ? "true" : "false",
                           std::get<bool>(value.node_->storage) ? 4U : 5U);
    case JcsValue::Kind::number: {
        const auto formatted = format_jcs_number(std::get<double>(value.node_->storage));
        if (!formatted) return Result<void>::failure(formatted.error());
        return write_bytes(formatted.value().data(), formatted.value().size());
    }
    case JcsValue::Kind::string:
        return write_escaped(std::get<Utf8String>(value.node_->storage));
    case JcsValue::Kind::array: {
        const auto open = write_byte('[');
        if (!open) return open;
        const auto& values = std::get<JcsValue::Node::Array>(value.node_->storage);
        for (std::size_t index = 0; index < values.size(); ++index) {
            if (index != 0U) { const auto comma = write_byte(','); if (!comma) return comma; }
            const auto item = write_value(values[index]);
            if (!item) return item;
        }
        return write_byte(']');
    }
    case JcsValue::Kind::object: {
        const auto open = write_byte('{');
        if (!open) return open;
        const auto& values = std::get<JcsValue::Node::Object>(value.node_->storage);
        for (std::size_t index = 0; index < values.size(); ++index) {
            if (index != 0U) { const auto comma = write_byte(','); if (!comma) return comma; }
            const auto key = write_escaped(values[index].first);
            if (!key) return key;
            const auto colon = write_byte(':');
            if (!colon) return colon;
            const auto item = write_value(values[index].second);
            if (!item) return item;
        }
        return write_byte('}');
    }
    }
    return Result<void>::failure(make_error(ErrorCode::internal_error, "unknown JCS value kind"));
}

Result<CanonicalWrite> CanonicalWriter::write(const JcsValue& value) {
    if (completed_ || failed_) {
        return Result<CanonicalWrite>::failure(failed_ ? first_error_ : make_error(ErrorCode::invalid_state, "canonical writer is one-shot"));
    }
    const auto written = write_value(value);
    if (!written) {
        if (!failed_) {
            first_error_ = written.error();
            failed_ = true;
        }
        return Result<CanonicalWrite>::failure(first_error_);
    }
    const auto digest = hasher_.finish();
    if (!digest) {
        first_error_ = digest.error();
        failed_ = true;
        return Result<CanonicalWrite>::failure(first_error_);
    }
    completed_ = true;
    return Result<CanonicalWrite>::success(CanonicalWrite{byte_count_, std::move(digest).value()});
}

} // namespace xra137
