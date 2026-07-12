#include "xra137/sha256.hpp"

#include <picosha2.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace xra137 {
namespace {
constexpr std::size_t k_chunk_size = 1024U * 1024U;
constexpr std::uint64_t k_max_sha256_bytes = (std::numeric_limits<std::uint64_t>::max)() / 8U;
} // namespace

struct Sha256::State final {
    picosha2::hash256_one_by_one hasher;
    std::uint64_t byte_count = 0;
    bool finished = false;
    Digest digest{};
};

Sha256::Sha256() : state_(std::make_unique<State>()) {}
Sha256::~Sha256() = default;
Sha256::Sha256(Sha256&&) noexcept = default;
Sha256& Sha256::operator=(Sha256&&) noexcept = default;

Result<void> Sha256::update(const std::uint8_t* bytes, std::size_t count) {
    if (!state_) {
        return Result<void>::failure(make_error(ErrorCode::invalid_state, "moved-from SHA-256 state"));
    }
    if (state_->finished) {
        return Result<void>::failure(make_error(ErrorCode::hash_finalized, "SHA-256 already finalized"));
    }
    if (count != 0U && bytes == nullptr) {
        return Result<void>::failure(make_error(ErrorCode::invalid_argument, "null SHA-256 input"));
    }
    if (count > k_max_sha256_bytes - state_->byte_count) {
        return Result<void>::failure(make_error(ErrorCode::size_overflow, "SHA-256 input exceeds bit-length limit"));
    }
    for (std::size_t offset = 0; offset < count;) {
        const std::size_t chunk = (std::min)(k_chunk_size, count - offset);
        state_->hasher.process(bytes + offset, bytes + offset + chunk);
        offset += chunk;
    }
    state_->byte_count += static_cast<std::uint64_t>(count);
    return Result<void>::success();
}

Result<void> Sha256::update(std::string_view bytes) {
    return update(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
}

Result<Sha256::Digest> Sha256::finish() {
    if (!state_) {
        return Result<Digest>::failure(make_error(ErrorCode::invalid_state, "moved-from SHA-256 state"));
    }
    if (!state_->finished) {
        state_->hasher.finish();
        state_->hasher.get_hash_bytes(state_->digest.begin(), state_->digest.end());
        state_->finished = true;
    }
    return Result<Digest>::success(state_->digest);
}

Result<Sha256::Digest> Sha256::one_shot(std::string_view bytes) {
    Sha256 hasher;
    const auto updated = hasher.update(bytes);
    if (!updated) {
        return Result<Digest>::failure(updated.error());
    }
    return hasher.finish();
}

std::string Sha256::hex(const Digest& digest) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.resize(digest.size() * 2U);
    for (std::size_t index = 0; index < digest.size(); ++index) {
        result[index * 2U] = digits[digest[index] >> 4U];
        result[index * 2U + 1U] = digits[digest[index] & 0x0fU];
    }
    return result;
}

} // namespace xra137
