// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/core/io.h
/**
 * @file
 * @brief Synchronous byte streams, local files, whole text files and the
 *   little-endian encoding of scalars.
 *
 * Every operation runs on the calling thread and completes before it
 * returns; none throws. Failures of the operating system are reported as
 * ErrorCode::kIo with provider "system" and the `errno` value as native
 * code.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_FILE_H_
#define IMCE_FOUNDATION_IO_FILE_H_

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief A synchronous source of bytes.
 *
 * Implementations are synchronous: they block until at least one byte is
 * available, the stream has ended or a failure occurred, and never report a
 * temporary "would block" state.
 * @note One source is used by one thread at a time.
 * @ingroup imce_foundation
 */
class ByteSource {
 public:
  /// Destroys the source.
  virtual ~ByteSource();

  /**
   * @brief Reads up to `destination.size()` bytes.
   * @param[out] destination Where the bytes go; a request of zero bytes
   *   succeeds without accessing it.
   * @return The number of bytes read, at most `destination.size()`; zero
   *   only at the end of the stream (or for an empty request); or a failed
   *   Status.
   */
  [[nodiscard]] virtual Result<std::size_t> ReadSome(
      std::span<std::byte> destination) noexcept = 0;

 protected:
  /// Constructs the base of a source.
  ByteSource() = default;
  /// Copies the base of a source.
  ByteSource(const ByteSource&) = default;
  /// Moves the base of a source.
  ByteSource(ByteSource&&) noexcept = default;
  /// Copies the base of a source.
  /// @return This source.
  ByteSource& operator=(const ByteSource&) = default;
  /// Moves the base of a source.
  /// @return This source.
  ByteSource& operator=(ByteSource&&) noexcept = default;
};

/**
 * @brief A synchronous receiver of bytes.
 * @note One sink is used by one thread at a time.
 * @ingroup imce_foundation
 */
class ByteSink {
 public:
  /// Destroys the sink.
  virtual ~ByteSink();

  /**
   * @brief Writes up to `source.size()` bytes.
   * @param[in] source The bytes; a request of zero bytes succeeds without
   *   accessing it.
   * @return The number of bytes written, at most `source.size()`, or a
   *   failed Status. Zero for a non-empty request means no progress.
   */
  [[nodiscard]] virtual Result<std::size_t> WriteSome(
      std::span<const std::byte> source) noexcept = 0;

 protected:
  /// Constructs the base of a sink.
  ByteSink() = default;
  /// Copies the base of a sink.
  ByteSink(const ByteSink&) = default;
  /// Moves the base of a sink.
  ByteSink(ByteSink&&) noexcept = default;
  /// Copies the base of a sink.
  /// @return This sink.
  ByteSink& operator=(const ByteSink&) = default;
  /// Moves the base of a sink.
  /// @return This sink.
  ByteSink& operator=(ByteSink&&) noexcept = default;
};

/**
 * @brief Reads exactly `destination.size()` bytes, calling
 *   ByteSource::ReadSome() until they are all read.
 * @param[in,out] source The source.
 * @param[out] destination Where the bytes go; its contents are unspecified
 *   on failure.
 * @return OK; kEndOfFile when the source ends first (also before the first
 *   byte); kInternal when the source reports more bytes than requested; or
 *   the source's own failure.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status ReadExact(ByteSource& source,
                               std::span<std::byte> destination) noexcept;

/**
 * @brief Writes all of `source`, calling ByteSink::WriteSome() until every
 *   byte is written.
 * @param[in,out] sink The sink.
 * @param[in] source The bytes.
 * @return OK; kIo when the sink makes no progress; kInternal when it
 *   reports more bytes than requested; or the sink's own failure.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteAll(ByteSink& sink,
                              std::span<const std::byte> source) noexcept;

namespace internal_foundation_io_file {
struct FileAccess;
}  // namespace internal_foundation_io_file

/**
 * @brief An open local file, for reading or for writing, in binary mode.
 *
 * Move-only. The destructor closes an open file and ignores a failure of
 * that close; call Close() to see it. A File opened for writing truncates
 * or creates its file.
 * @note One File is used by one thread at a time.
 * @ingroup imce_foundation
 */
class File final : public ByteSource, public ByteSink {
 public:
  File(const File&) = delete;
  File& operator=(const File&) = delete;

  /**
   * @brief Takes the file of `other`, which is left closed.
   * @param[in,out] other The file moved from.
   */
  File(File&& other) noexcept;

  /**
   * @brief Takes the file of `other`, which is left closed.
   *
   * This File must be closed first (a caller contract, checked by an
   * assertion), so that a failure of its close cannot be lost.
   * @param[in,out] other The file moved from.
   * @return This file.
   */
  File& operator=(File&& other) noexcept;

  /// Closes an open file, ignoring a failure of the close.
  ~File() override;

  /// @return Whether a file is open.
  [[nodiscard]] bool is_open() const noexcept { return handle_ != nullptr; }
  /// @return Whether the file is open for reading.
  [[nodiscard]] bool readable() const noexcept { return readable_; }
  /// @return Whether the file is open for writing.
  [[nodiscard]] bool writable() const noexcept { return writable_; }

  /**
   * @brief Reads up to `destination.size()` bytes.
   * @param[out] destination Where the bytes go.
   * @return The number read (zero at the end of the file), kInvalidState if
   *   the file is not open for reading, or kIo if the read fails (also
   *   after a partial read, whose bytes are then not counted).
   */
  [[nodiscard]] Result<std::size_t> ReadSome(
      std::span<std::byte> destination) noexcept override;

  /**
   * @brief Writes up to `source.size()` bytes.
   * @param[in] source The bytes.
   * @return The number written, kInvalidState if the file is not open for
   *   writing, or kIo if the write fails (also after a partial write).
   */
  [[nodiscard]] Result<std::size_t> WriteSome(
      std::span<const std::byte> source) noexcept override;

  /**
   * @brief Passes buffered bytes to the operating system.
   * @return OK, kInvalidState if the file is not open for writing, or kIo.
   */
  [[nodiscard]] Status Flush() noexcept;

  /**
   * @brief Closes the file; closing a closed file does nothing.
   * @return OK, or kIo (with the `errno` value as native code) if the close
   *   fails; the file is closed either way.
   */
  [[nodiscard]] Status Close() noexcept;

 private:
  friend struct internal_foundation_io_file::FileAccess;
  File(void* handle, bool readable, bool writable) noexcept;

  void* handle_ = nullptr;
  bool readable_ = false;
  bool writable_ = false;
};

/**
 * @brief Opens a file for reading.
 * @param[in] path The file.
 * @return The open file, kInvalidArgument if `path` holds a NUL character,
 *   or kIo (provider "system") if it cannot be opened.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<File> OpenFileForRead(
    const std::filesystem::path& path) noexcept;

/**
 * @brief Opens a file for writing, creating it or truncating it.
 * @param[in] path The file.
 * @return The open file, kInvalidArgument if `path` holds a NUL character,
 *   or kIo (provider "system") if it cannot be opened.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<File> OpenFileForWrite(
    const std::filesystem::path& path) noexcept;

/**
 * @brief Reads a whole file as bytes into a string.
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest size accepted.
 * @return The contents; kInvalidArgument if `path` holds a NUL character;
 *   kIo if the file cannot be opened, read or closed;
 *   kOverflow if it holds more than `maximum_bytes` bytes; kAllocation if
 *   the string cannot be allocated.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> ReadTextFile(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept;

/**
 * @brief Writes `text` as the whole contents of a file, creating or
 *   truncating it, then flushes and closes it.
 * @param[in] path The file.
 * @param[in] text The bytes to write.
 * @return OK, kInvalidArgument if `path` holds a NUL character, or kIo if
 *   the file cannot be opened, written, flushed or
 *   closed.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteTextFile(const std::filesystem::path& path,
                                   std::string_view text) noexcept;

/**
 * @brief A scalar with a little-endian encoding: an integer of 1, 2, 4 or
 *   8 bytes other than `bool`, or an IEC 559 `float` or `double`, not
 *   cv-qualified.
 * @ingroup imce_foundation
 */
template <typename T>
concept LittleEndianScalar =
    std::same_as<T, std::remove_cv_t<T>> &&
    ((std::integral<T> && !std::same_as<T, bool> &&
      (sizeof(T) == sizeof(std::uint8_t) ||
       sizeof(T) == sizeof(std::uint16_t) ||
       sizeof(T) == sizeof(std::uint32_t) ||
       sizeof(T) == sizeof(std::uint64_t))) ||
     (std::floating_point<T> && std::numeric_limits<T>::is_iec559 &&
      (sizeof(T) == sizeof(std::uint32_t) ||
       sizeof(T) == sizeof(std::uint64_t))));

namespace internal_foundation_io_file {

/// The unsigned integer of the size of `T`.
template <LittleEndianScalar T>
using UnsignedScalar = std::conditional_t<
    sizeof(T) == sizeof(std::uint8_t), std::uint8_t,
    std::conditional_t<sizeof(T) == sizeof(std::uint16_t), std::uint16_t,
                       std::conditional_t<sizeof(T) == sizeof(std::uint32_t),
                                          std::uint32_t, std::uint64_t>>>;

/**
 * @brief The bits of `value` as an unsigned integer.
 * @param[in] value The scalar.
 * @return Its object representation (two's complement for signed types).
 */
template <LittleEndianScalar T>
[[nodiscard]] UnsignedScalar<T> ToUnsignedBits(T value) noexcept {
  using Unsigned = UnsignedScalar<T>;
  if constexpr (std::floating_point<T> || std::is_signed_v<T>) {
    return std::bit_cast<Unsigned>(value);
  } else {
    return static_cast<Unsigned>(value);
  }
}

/**
 * @brief The scalar with the given bits.
 * @param[in] bits Its object representation.
 * @return The scalar.
 */
template <LittleEndianScalar T>
[[nodiscard]] T FromUnsignedBits(UnsignedScalar<T> bits) noexcept {
  if constexpr (std::floating_point<T> || std::is_signed_v<T>) {
    return std::bit_cast<T>(bits);
  } else {
    return static_cast<T>(bits);
  }
}

}  // namespace internal_foundation_io_file

/**
 * @brief Writes the bits of `value`, least significant byte first.
 *
 * Floating-point values keep every bit, NaN payloads and the sign of zero
 * included.
 * @param[in] value The scalar.
 * @param[out] destination Exactly `sizeof(T)` bytes; unchanged on failure.
 * @return OK, or kEncoding for a destination of another size.
 * @ingroup imce_foundation
 */
template <LittleEndianScalar T>
[[nodiscard]] Status EncodeLittleEndian(
    T value, std::span<std::byte> destination) noexcept {
  if (destination.size() != sizeof(T)) {
    return Status(ErrorCode::kEncoding,
                  "the little-endian destination has the wrong size");
  }
  using Unsigned = internal_foundation_io_file::UnsignedScalar<T>;
  Unsigned bits = internal_foundation_io_file::ToUnsignedBits(value);
  for (std::size_t index = 0; index < sizeof(T); ++index) {
    destination[index] =
        static_cast<std::byte>(bits & static_cast<Unsigned>(0xffU));
    if constexpr (sizeof(T) > sizeof(std::uint8_t)) {
      bits >>= 8U;
    }
  }
  return Status::Ok();
}

/**
 * @brief Reads a scalar written by EncodeLittleEndian().
 * @param[in] source Exactly `sizeof(T)` bytes.
 * @return The scalar, or kEncoding for a source of another size.
 * @ingroup imce_foundation
 */
template <LittleEndianScalar T>
[[nodiscard]] Result<T> DecodeLittleEndian(
    std::span<const std::byte> source) noexcept {
  if (source.size() != sizeof(T)) {
    return Status(ErrorCode::kEncoding,
                  "the little-endian source has the wrong size");
  }
  using Unsigned = internal_foundation_io_file::UnsignedScalar<T>;
  Unsigned bits = 0;
  for (std::size_t index = 0; index < sizeof(T); ++index) {
    const auto byte =
        static_cast<Unsigned>(std::to_integer<unsigned int>(source[index]));
    bits = static_cast<Unsigned>(bits | (byte << (index * 8U)));
  }
  return internal_foundation_io_file::FromUnsignedBits<T>(bits);
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_FILE_H_
