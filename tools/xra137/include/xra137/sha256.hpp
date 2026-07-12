#pragma once

#include "xra137/result.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace xra137 {

class Sha256 final {
public:
    using Digest = std::array<std::uint8_t, 32>;

    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    Sha256(Sha256&&) noexcept;
    Sha256& operator=(Sha256&&) noexcept;

    [[nodiscard]] Result<void> update(const std::uint8_t* bytes, std::size_t count);
    [[nodiscard]] Result<void> update(std::string_view bytes);
    [[nodiscard]] Result<Digest> finish();
    [[nodiscard]] static Result<Digest> one_shot(std::string_view bytes);
    [[nodiscard]] static std::string hex(const Digest& digest);

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace xra137
