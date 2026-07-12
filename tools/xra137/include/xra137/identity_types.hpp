#pragma once

#include "xra137/result.hpp"
#include "xra137/sha256.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace xra137 {

using Sha256Digest = Sha256::Digest;

template <typename Brand>
class TaggedDigest final {
public:
    TaggedDigest() = delete;
    TaggedDigest(const TaggedDigest&) = default;
    TaggedDigest(TaggedDigest&&) noexcept = default;
    TaggedDigest& operator=(const TaggedDigest&) = default;
    TaggedDigest& operator=(TaggedDigest&&) noexcept = default;

    [[nodiscard]] static TaggedDigest from_digest(Sha256Digest digest) {
        return TaggedDigest(std::move(digest));
    }

    [[nodiscard]] static Result<TaggedDigest> parse_lower_hex(std::string_view text) {
        if (text.size() != 64) {
            return Result<TaggedDigest>::failure(
                make_error(ErrorCode::invalid_digest, "digest must contain exactly 64 lowercase hexadecimal characters"));
        }

        Sha256Digest digest{};
        for (std::size_t index = 0; index < digest.size(); ++index) {
            const int high = hex_value(text[index * 2]);
            const int low = hex_value(text[index * 2 + 1]);
            if (high < 0 || low < 0) {
                return Result<TaggedDigest>::failure(
                    make_error(ErrorCode::invalid_digest, "digest contains a non-lowercase-hexadecimal character"));
            }
            digest[index] = static_cast<std::uint8_t>((high << 4) | low);
        }
        return Result<TaggedDigest>::success(from_digest(std::move(digest)));
    }

    [[nodiscard]] std::string lower_hex() const { return Sha256::hex(digest_); }
    [[nodiscard]] const Sha256Digest& bytes() const noexcept { return digest_; }

    friend bool operator==(const TaggedDigest& left, const TaggedDigest& right) noexcept {
        return left.digest_ == right.digest_;
    }
    friend bool operator!=(const TaggedDigest& left, const TaggedDigest& right) noexcept {
        return !(left == right);
    }
    friend bool operator<(const TaggedDigest& left, const TaggedDigest& right) noexcept {
        return left.digest_ < right.digest_;
    }

private:
    explicit TaggedDigest(Sha256Digest digest) : digest_(std::move(digest)) {}

    [[nodiscard]] static int hex_value(char character) noexcept {
        if (character >= '0' && character <= '9') {
            return character - '0';
        }
        if (character >= 'a' && character <= 'f') {
            return character - 'a' + 10;
        }
        return -1;
    }

    Sha256Digest digest_;
};

namespace identity_brand {
struct PolicyId;
struct CandidateId;
struct MaterializationId;
struct AttemptId;
struct JobId;
struct ResultId;
struct IncludeTraceId;
struct ToolchainId;
struct ResolverHarnessId;
struct SnapshotTreeDigest;
struct SourceSha256;
struct FileSha256;
struct IncludeClosureDigest;
struct ArtifactSha256;
} // namespace identity_brand

using PolicyId = TaggedDigest<identity_brand::PolicyId>;
using CandidateId = TaggedDigest<identity_brand::CandidateId>;
using MaterializationId = TaggedDigest<identity_brand::MaterializationId>;
using AttemptId = TaggedDigest<identity_brand::AttemptId>;
using JobId = TaggedDigest<identity_brand::JobId>;
using ResultId = TaggedDigest<identity_brand::ResultId>;
using IncludeTraceId = TaggedDigest<identity_brand::IncludeTraceId>;
using ToolchainId = TaggedDigest<identity_brand::ToolchainId>;
using ResolverHarnessId = TaggedDigest<identity_brand::ResolverHarnessId>;
using SnapshotTreeDigest = TaggedDigest<identity_brand::SnapshotTreeDigest>;
using SourceSha256 = TaggedDigest<identity_brand::SourceSha256>;
using FileSha256 = TaggedDigest<identity_brand::FileSha256>;
using IncludeClosureDigest = TaggedDigest<identity_brand::IncludeClosureDigest>;
using ArtifactSha256 = TaggedDigest<identity_brand::ArtifactSha256>;

} // namespace xra137
