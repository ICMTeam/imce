// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Append streams: a file that grows by whole data files (frames),
 *   for example one per completed step.
 *
 * **Byte layout, version 1** (little-endian). A 16-byte header: magic
 * `89 49 4D 43 53 0D 0A 1A`, u32 version 1, u32 byte-order mark
 * `0x01020304`. Then frames: a u64 length and that many bytes, which are a
 * whole data file (container.h) of that length, with its own checksum.
 *
 * **Durability.** Each Append() writes its frame with `write` calls at the
 * end of the file and flushes it to the device (`fsync`) before it returns.
 * If a write or the flush fails, Append() cuts the file back to its length
 * before the call. A process that stops during an append (a crash, a
 * power loss) can leave a partial last frame; the reader then refuses the
 * stream with kEndOfFile "append stream: truncated frame" and does not
 * guess the complete frames: this module offers no recovery.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_DATA_APPEND_STREAM_H_
#define IMCE_FOUNDATION_IO_DATA_APPEND_STREAM_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

namespace imce {

namespace internal_foundation_io_data_append {
struct StreamAccess;
}  // namespace internal_foundation_io_data_append

/**
 * @brief An append stream open for appending; made by CreateAppendStream()
 *   or OpenAppendStream().
 *
 * Move-only. The destructor closes an open stream and ignores a failure of
 * that close; call Close() to see it.
 * @note The caller serializes every Append() to a file, across streams,
 *   threads and processes: one append to a file runs at a time (not
 *   checked). The size check of Append() detects a change made by an
 *   earlier, completed append through another stream; it is not a lock,
 *   and appends that overlap in time can interleave their bytes or cut
 *   each other's frames.
 * @ingroup imce_foundation
 */
class AppendStream final {
 public:
  AppendStream(const AppendStream&) = delete;
  AppendStream& operator=(const AppendStream&) = delete;

  /**
   * @brief Takes the file of `other`, which is left closed.
   * @param[in,out] other The stream moved from.
   */
  AppendStream(AppendStream&& other) noexcept;

  /**
   * @brief Closes this stream (ignoring a failure) and takes the file of
   *   `other`, which is left closed.
   * @param[in,out] other The stream moved from.
   * @return This stream.
   */
  AppendStream& operator=(AppendStream&& other) noexcept;

  /// Closes an open stream, ignoring a failure of the close.
  ~AppendStream();

  /// @return Whether the stream is open.
  [[nodiscard]] bool is_open() const noexcept { return descriptor_ >= 0; }

  /// @return The number of frames in the stream.
  [[nodiscard]] std::int64_t frames() const noexcept { return frames_; }

  /**
   * @brief Appends `file` as one frame and flushes it to the device.
   * @param[in] file The frame's contents.
   * @return OK; kInvalidState for a closed stream; the failures of
   *   EncodeDataFile() (nothing is written); kInvalidState "append stream:
   *   the file changed since the last append" when the file's size is not
   *   the one this stream left (another stream appended, or the file was
   *   cut; nothing is written), so the cut-back below never removes bytes
   *   this stream did not write when the file is not changed between this
   *   check and the cut; kIo (provider "system") when the size cannot be
   *   read, or when a write or the flush fails, after cutting the file
   *   back to its earlier length. If that cut fails too, the stream is
   *   closed and the file may hold a partial frame.
   */
  [[nodiscard]] Status Append(const DataFile& file) noexcept;

  /**
   * @brief Closes the stream; closing a closed stream does nothing.
   * @return OK, or kIo (provider "system") if the close fails; the stream
   *   is closed either way.
   */
  [[nodiscard]] Status Close() noexcept;

 private:
  friend struct internal_foundation_io_data_append::StreamAccess;
  AppendStream(int descriptor, std::uint64_t length,
               std::int64_t frames) noexcept;

  int descriptor_ = -1;
  std::uint64_t length_ = 0;
  std::int64_t frames_ = 0;
};

/**
 * @brief Creates a new, empty append stream at `path`: the file is created
 *   only if it does not exist (`O_EXCL`), and its header is written and
 *   flushed to the device. If a write or the flush fails, the file is
 *   removed (a failure of that removal is not reported: the file may then
 *   remain, holding a partial header).
 * @param[in] path The file; it must not exist.
 * @return The stream; kInvalidArgument for an empty path or one holding a
 *   NUL character; kIo (provider "system") with native code `EEXIST` when
 *   `path` exists, or for another failure.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<AppendStream> CreateAppendStream(
    const std::filesystem::path& path) noexcept;

/**
 * @brief Opens an existing append stream for appending after checking it
 *   as ReadAppendStream() does.
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @return The stream; the failures of ReadAppendStream(); kIo (provider
 *   "system") when it cannot be opened for writing; kInvalidState when its
 *   size changed between the check and the opening.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<AppendStream> OpenAppendStream(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept;

/**
 * @brief Reads every frame of an append stream.
 *
 * Besides the failures of imce::ReadTextFile() (kOverflow for a file
 * larger than `maximum_bytes`; the read holds the file and its decoded
 * frames), refuses with: kEndOfFile "append stream:
 * truncated header" (fewer than 8 bytes); kEncoding "append stream: bad
 * magic"; kEndOfFile "append stream: truncated header" (fewer than 16
 * bytes); kVersion "append stream: unsupported version"; kEncoding "append
 * stream: foreign byte order" or "append stream: bad byte-order mark";
 * kEndOfFile "append stream: truncated frame" (fewer than 8 bytes of a
 * length, or fewer bytes than the length states); kEncoding "append
 * stream: frame length below minimum" (below 72); and, for a frame, the
 * refusals of DecodeDataFile().
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @return The frames, in order.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::vector<DataFile>> ReadAppendStream(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_DATA_APPEND_STREAM_H_
