// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief SHA-256 digests (FIPS 180-4) of bytes, strings and files, and the
 *   provenance of a data file (its size and digest).
 *
 * Written from FIPS 180-4, section 6.2: the message is padded with a 1 bit,
 * zero bits and its length in bits as a 64-bit big-endian integer to a
 * multiple of 512 bits, and each 512-bit block updates the eight 32-bit
 * working variables through 64 rounds with the constants of section 4.2.2
 * from the initial value of section 5.3.3. Messages are byte strings of
 * fewer than @f$2^{61}@f$ bytes (the length in bits must fit 64 bits).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_SHA256_H_
#define IMCE_FOUNDATION_IO_SHA256_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief A SHA-256 digest: 32 bytes, in the order FIPS 180-4 writes them.
 * @ingroup imce_foundation
 */
using Sha256Digest = std::array<std::byte, 32>;

/**
 * @brief The longest message, in bytes: @f$2^{61} - 1@f$, so that its
 *   length in bits fits 64 bits.
 * @ingroup imce_foundation
 */
inline constexpr std::uint64_t kMaxSha256Bytes = (std::uint64_t{1} << 61U) - 1U;

/**
 * @brief An incremental SHA-256 computation.
 *
 * Update() may be called any number of times with consecutive parts of the
 * message; Finish() returns the digest of everything passed and resets the
 * object to the empty message. A value type; copies continue
 * independently.
 * @note One object is used by one thread at a time.
 * @ingroup imce_foundation
 */
class Sha256 {
 public:
  /// Starts the digest of the empty message.
  Sha256() noexcept;

  /**
   * @brief Appends `bytes` to the message.
   * @param[in] bytes The next part of the message.
   */
  void Update(std::span<const std::byte> bytes) noexcept;

  /**
   * @brief Appends the bytes of `text` to the message.
   * @param[in] text The next part of the message, as bytes.
   */
  void Update(std::string_view text) noexcept;

  /**
   * @brief Completes the digest and starts again with the empty message.
   * @return The digest of the message passed since construction or the last
   *   Finish().
   */
  [[nodiscard]] Sha256Digest Finish() noexcept;

 private:
  void Compress(const std::byte* block) noexcept;

  std::array<std::uint32_t, 8> state_{};
  std::array<std::byte, 64> buffer_{};
  std::size_t buffered_ = 0;
  std::uint64_t length_ = 0;
};

/**
 * @brief The SHA-256 digest of `bytes`.
 * @param[in] bytes The message.
 * @return Its digest.
 * @ingroup imce_foundation
 */
[[nodiscard]] Sha256Digest ComputeSha256(
    std::span<const std::byte> bytes) noexcept;

/**
 * @brief The SHA-256 digest of the bytes of `text`.
 * @param[in] text The message.
 * @return Its digest.
 * @ingroup imce_foundation
 */
[[nodiscard]] Sha256Digest ComputeSha256(std::string_view text) noexcept;

/**
 * @brief The digest in lower-case hexadecimal, 64 characters.
 * @param[in] digest The digest.
 * @return The text, or kAllocation if the string cannot be allocated.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> ToHex(const Sha256Digest& digest) noexcept;

/**
 * @brief The provenance of a data file: what identifies its contents.
 * @ingroup imce_foundation
 */
struct FileProvenance {
  std::uint64_t bytes = 0;  ///< The size of the file in bytes.
  Sha256Digest sha256{};    ///< The SHA-256 digest of its contents.
};

/**
 * @brief Reads a file and returns its size and SHA-256 digest.
 *
 * The file is read in pieces, so its size is not limited by memory. The
 * provenance of a build (engine version and commit) belongs to the records
 * and the engine, not to this function.
 * @param[in] path The file.
 * @return Its provenance, kInvalidArgument if `path` holds a NUL
 *   character, kIo if it cannot be opened, read or closed, or kOverflow if
 *   it is longer than kMaxSha256Bytes.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<FileProvenance> DescribeFile(
    const std::filesystem::path& path) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_SHA256_H_
