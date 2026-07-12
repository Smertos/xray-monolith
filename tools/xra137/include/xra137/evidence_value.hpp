#pragma once

#include <cassert>
#include <utility>
#include <variant>

namespace xra137 {

template <typename T>
class EvidenceValue final {
public:
    [[nodiscard]] static EvidenceValue known(T value) {
        return EvidenceValue(State::known, std::move(value));
    }
    [[nodiscard]] static EvidenceValue inapplicable() {
        return EvidenceValue(State::inapplicable);
    }
    [[nodiscard]] static EvidenceValue unknown() {
        return EvidenceValue(State::unknown);
    }

    [[nodiscard]] bool is_known() const noexcept { return state_ == State::known; }
    [[nodiscard]] bool is_inapplicable() const noexcept { return state_ == State::inapplicable; }
    [[nodiscard]] bool is_unknown() const noexcept { return state_ == State::unknown; }

    [[nodiscard]] const T& known_value() const & {
        assert(is_known());
        return std::get<T>(storage_);
    }
    [[nodiscard]] T& known_value() & {
        assert(is_known());
        return std::get<T>(storage_);
    }
    [[nodiscard]] T&& known_value() && {
        assert(is_known());
        return std::get<T>(std::move(storage_));
    }

private:
    enum class State { known, inapplicable, unknown };

    explicit EvidenceValue(State state) : state_(state), storage_(std::monostate{}) {}
    EvidenceValue(State state, T value) : state_(state), storage_(std::move(value)) {}

    State state_;
    std::variant<std::monostate, T> storage_;
};

} // namespace xra137
