#pragma once

#include <cassert>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace xra137 {

enum class ErrorCode {
    invalid_argument,
    invalid_state,
    invalid_utf8,
    invalid_number,
    duplicate_object_key,
    size_overflow,
    sink_write_failed,
    hash_finalized,
    internal_error,
    invalid_json,
    resource_limit_exceeded,
    invalid_digest,
    invalid_vocabulary,
};

struct Error final {
    ErrorCode code;
    std::string message;
};

template <typename T>
class Result final {
public:
    static Result success(T value) { return Result(std::make_unique<T>(std::move(value)), std::nullopt); }
    static Result failure(Error error) { return Result(nullptr, std::move(error)); }

    Result(const Result&) = delete;
    Result(Result&& other)
        : value_(std::move(other.value_)), error_(std::move(other.error_)) {
        other.mark_moved_from();
        assert_invariant();
    }
    Result& operator=(const Result&) = delete;
    Result& operator=(Result&& other) {
        if (this != &other) {
            value_ = std::move(other.value_);
            error_ = std::move(other.error_);
            other.mark_moved_from();
            assert_invariant();
        }
        return *this;
    }

    [[nodiscard]] bool ok() const noexcept { return value_ != nullptr; }
    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] const T& value() const & { assert(ok()); return *value_; }
    [[nodiscard]] T& value() & { assert(ok()); return *value_; }
    [[nodiscard]] T&& value() && { assert(ok()); return std::move(*value_); }
    [[nodiscard]] const Error& error() const & { assert(!ok() && error_); return *error_; }
    [[nodiscard]] Error&& error() && { assert(!ok() && error_); return std::move(*error_); }

private:
    Result(std::unique_ptr<T> value, std::optional<Error> error)
        : value_(std::move(value)), error_(std::move(error)) { assert_invariant(); }

    void mark_moved_from() {
        value_.reset();
        error_.emplace(Error{ErrorCode::invalid_state, {}});
    }
    void assert_invariant() const { assert(static_cast<bool>(value_) != static_cast<bool>(error_)); }

    std::unique_ptr<T> value_;
    std::optional<Error> error_;
};

template <>
class Result<void> final {
public:
    static Result success() { return Result(true, Error{ErrorCode::internal_error, {}}); }
    static Result failure(Error error) { return Result(false, std::move(error)); }

    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;
    Result(Result&& other) noexcept
        : ok_(other.ok_), error_(std::move(other.error_)) {
        other.mark_moved_from();
    }
    Result& operator=(Result&& other) noexcept {
        if (this != &other) {
            ok_ = other.ok_;
            error_ = std::move(other.error_);
            other.mark_moved_from();
        }
        return *this;
    }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok(); }
    void value() const { assert(ok()); }
    [[nodiscard]] const Error& error() const & { assert(!ok()); return error_; }
    [[nodiscard]] Error&& error() && { assert(!ok()); return std::move(error_); }

private:
    Result(bool ok, Error error) : ok_(ok), error_(std::move(error)) {}
    void mark_moved_from() {
        ok_ = false;
        error_ = Error{ErrorCode::invalid_state, {}};
    }

    bool ok_;
    Error error_;
};

inline Error make_error(ErrorCode code, const char* message) {
    return Error{code, message};
}

} // namespace xra137
