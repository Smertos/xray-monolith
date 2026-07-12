#pragma once

#include "xra137/jcs_value.hpp"
#include "xra137/sha256.hpp"

#include <cstddef>
#include <cstdint>

namespace xra137 {

class ByteSink {
public:
    virtual ~ByteSink() = default;
    // On success, the sink has accepted every byte in this span. On failure it
    // may have retained bytes, so callers must not attempt a rollback.
    [[nodiscard]] virtual Result<void> write(const std::uint8_t* bytes, std::size_t count) = 0;
};

struct CanonicalWrite final {
    std::size_t byte_count;
    Sha256::Digest digest;
};

class CanonicalWriter final {
public:
    explicit CanonicalWriter(ByteSink& sink) noexcept : sink_(sink) {}
    CanonicalWriter(const CanonicalWriter&) = delete;
    CanonicalWriter& operator=(const CanonicalWriter&) = delete;
    CanonicalWriter(CanonicalWriter&&) = delete;
    CanonicalWriter& operator=(CanonicalWriter&&) = delete;
    [[nodiscard]] Result<CanonicalWrite> write(const JcsValue& value);

private:
    [[nodiscard]] Result<void> write_value(const JcsValue& value);
    [[nodiscard]] Result<void> write_escaped(const Utf8String& value);
    [[nodiscard]] Result<void> write_bytes(const char* bytes, std::size_t count);
    [[nodiscard]] Result<void> write_byte(char byte);

    ByteSink& sink_;
    Sha256 hasher_;
    std::size_t byte_count_ = 0;
    Error first_error_{ErrorCode::internal_error, {}};
    bool failed_ = false;
    bool completed_ = false;
};

} // namespace xra137
