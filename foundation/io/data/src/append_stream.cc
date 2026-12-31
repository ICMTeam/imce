// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/data/append_stream.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "container_format.h"
#include "data_text.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace internal_foundation_io_data {
namespace {

constexpr std::array<std::uint8_t, 8> kStreamMagic = {0x89, 0x49, 0x4D, 0x43,
                                                      0x53, 0x0D, 0x0A, 0x1A};
constexpr std::uint32_t kStreamVersion = 1;
constexpr std::size_t kStreamHeaderBytes = 16;
constexpr std::size_t kFrameLengthBytes = 8;

std::array<std::byte, kStreamHeaderBytes> StreamHeader() noexcept {
  std::array<std::byte, kStreamHeaderBytes> header{};
  for (std::size_t i = 0; i < kStreamMagic.size(); ++i) {
    header[i] = static_cast<std::byte>(kStreamMagic[i]);
  }
  const std::span<std::byte> bytes(header);
  static_cast<void>(EncodeLittleEndian(kStreamVersion, bytes.subspan(8, 4)));
  static_cast<void>(EncodeLittleEndian(kByteOrderMark, bytes.subspan(12, 4)));
  return header;
}

Status CheckStreamHeader(std::span<const std::byte> bytes) noexcept {
  if (bytes.size() < kStreamMagic.size()) {
    return Status(ErrorCode::kEndOfFile, "append stream: truncated header");
  }
  for (std::size_t i = 0; i < kStreamMagic.size(); ++i) {
    if (bytes[i] != static_cast<std::byte>(kStreamMagic[i])) {
      return Status(ErrorCode::kEncoding, "append stream: bad magic");
    }
  }
  if (bytes.size() < kStreamHeaderBytes) {
    return Status(ErrorCode::kEndOfFile, "append stream: truncated header");
  }
  if (*DecodeLittleEndian<std::uint32_t>(bytes.subspan(8, 4)) !=
      kStreamVersion) {
    return Status(ErrorCode::kVersion, "append stream: unsupported version");
  }
  const std::uint32_t mark =
      *DecodeLittleEndian<std::uint32_t>(bytes.subspan(12, 4));
  if (mark == kForeignByteOrderMark) {
    return Status(ErrorCode::kEncoding, "append stream: foreign byte order");
  }
  if (mark != kByteOrderMark) {
    return Status(ErrorCode::kEncoding, "append stream: bad byte-order mark");
  }
  return Status::Ok();
}

// Decodes every frame of the stream `bytes` into `frames`.
Status DecodeStream(std::span<const std::byte> bytes,
                    std::vector<DataFile>& frames) {
  if (Status header = CheckStreamHeader(bytes); !header.ok()) {
    return header;
  }
  std::size_t at = kStreamHeaderBytes;
  while (at < bytes.size()) {
    if (bytes.size() - at < kFrameLengthBytes) {
      return Status(ErrorCode::kEndOfFile, "append stream: truncated frame");
    }
    const std::uint64_t length = *DecodeLittleEndian<std::uint64_t>(
        bytes.subspan(at, kFrameLengthBytes));
    at += kFrameLengthBytes;
    if (length > bytes.size() - at) {
      return Status(ErrorCode::kEndOfFile, "append stream: truncated frame");
    }
    if (length < kMinimumBytes) {
      return Status(ErrorCode::kEncoding,
                    "append stream: frame length below minimum");
    }
    Result<DataFile> frame =
        DecodeDataFile(bytes.subspan(at, static_cast<std::size_t>(length)));
    if (!frame.ok()) {
      return frame.status();
    }
    frames.push_back(std::move(*frame));
    at += static_cast<std::size_t>(length);
  }
  return Status::Ok();
}

}  // namespace
}  // namespace internal_foundation_io_data

namespace internal_foundation_io_data_append {
struct StreamAccess {
  static AppendStream Make(int descriptor, std::uint64_t length,
                           std::int64_t frames) noexcept {
    return {descriptor, length, frames};
  }
};
}  // namespace internal_foundation_io_data_append

AppendStream::AppendStream(int descriptor, std::uint64_t length,
                           std::int64_t frames) noexcept
    : descriptor_(descriptor), length_(length), frames_(frames) {}

AppendStream::AppendStream(AppendStream&& other) noexcept
    : descriptor_(std::exchange(other.descriptor_, -1)),
      length_(std::exchange(other.length_, 0)),
      frames_(std::exchange(other.frames_, 0)) {}

AppendStream& AppendStream::operator=(AppendStream&& other) noexcept {
  if (this != &other) {
    static_cast<void>(Close());
    descriptor_ = std::exchange(other.descriptor_, -1);
    length_ = std::exchange(other.length_, 0);
    frames_ = std::exchange(other.frames_, 0);
  }
  return *this;
}

AppendStream::~AppendStream() { static_cast<void>(Close()); }

Result<AppendStream> CreateAppendStream(
    const std::filesystem::path& path) noexcept {
  using internal_foundation_io_data::SystemError;
  if (path.empty() || path.native().find('\0') != std::string::npos) {
    return Status(ErrorCode::kInvalidArgument, "append stream: invalid path");
  }
  const int descriptor = ::open(
      path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_APPEND | O_CLOEXEC, 0666);
  if (descriptor < 0) {
    return SystemError("append stream: the file cannot be created", errno);
  }
  const auto header = internal_foundation_io_data::StreamHeader();
  int error = internal_foundation_io_data::WriteFully(descriptor, header);
  if (error == 0 && ::fsync(descriptor) != 0) {
    error = errno;
  }
  if (error != 0) {
    static_cast<void>(::close(descriptor));
    static_cast<void>(::unlink(path.c_str()));
    return SystemError("append stream: the header cannot be written", error);
  }
  return internal_foundation_io_data_append::StreamAccess::Make(
      descriptor, header.size(), 0);
}

Result<AppendStream> OpenAppendStream(const std::filesystem::path& path,
                                      std::size_t maximum_bytes) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  std::int64_t frames = 0;
  try {
    std::vector<DataFile> decoded;
    if (Status read = internal_foundation_io_data::DecodeStream(
            std::as_bytes(std::span<const char>(*text)), decoded);
        !read.ok()) {
      return read;
    }
    frames = static_cast<std::int64_t>(decoded.size());
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "append stream: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "append stream: out of memory");
  }
  const int descriptor = ::open(path.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC);
  if (descriptor < 0) {
    return internal_foundation_io_data::SystemError(
        "append stream: the file cannot be opened", errno);
  }
  struct stat status{};
  if (::fstat(descriptor, &status) != 0 ||
      static_cast<std::uint64_t>(status.st_size) != text->size()) {
    static_cast<void>(::close(descriptor));
    return Status(ErrorCode::kInvalidState,
                  "append stream: the file changed while it was opened");
  }
  return internal_foundation_io_data_append::StreamAccess::Make(
      descriptor, text->size(), frames);
}

Status AppendStream::Append(const DataFile& file) noexcept {
  if (descriptor_ < 0) {
    return Status(ErrorCode::kInvalidState, "append stream: closed");
  }
  Result<std::vector<std::byte>> bytes = EncodeDataFile(file);
  if (!bytes.ok()) {
    return bytes.status();
  }
  // Another stream (or anything else) that changed the file since this
  // stream's last append would lose its bytes to the cut-back below.
  struct stat status{};
  if (::fstat(descriptor_, &status) != 0) {
    return internal_foundation_io_data::SystemError(
        "append stream: the file cannot be examined", errno);
  }
  if (status.st_size < 0 ||
      static_cast<std::uint64_t>(status.st_size) != length_) {
    return Status(ErrorCode::kInvalidState,
                  "append stream: the file changed since the last append");
  }
  std::array<std::byte, internal_foundation_io_data::kFrameLengthBytes>
      length{};
  static_cast<void>(EncodeLittleEndian(
      static_cast<std::uint64_t>(bytes->size()), std::span<std::byte>(length)));
  int error = internal_foundation_io_data::WriteFully(descriptor_, length);
  if (error == 0) {
    error = internal_foundation_io_data::WriteFully(descriptor_, *bytes);
  }
  if (error == 0 && ::fsync(descriptor_) != 0) {
    error = errno;
  }
  if (error != 0) {
    if (::ftruncate(descriptor_, static_cast<off_t>(length_)) != 0) {
      static_cast<void>(Close());
    }
    return internal_foundation_io_data::SystemError(
        "append stream: the frame cannot be written", error);
  }
  length_ += length.size() + bytes->size();
  ++frames_;
  return Status::Ok();
}

Status AppendStream::Close() noexcept {
  if (descriptor_ < 0) {
    return Status::Ok();
  }
  const int descriptor = std::exchange(descriptor_, -1);
  if (::close(descriptor) != 0) {
    return internal_foundation_io_data::SystemError(
        "append stream: the file cannot be closed", errno);
  }
  return Status::Ok();
}

Result<std::vector<DataFile>> ReadAppendStream(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  try {
    std::vector<DataFile> frames;
    if (Status read = internal_foundation_io_data::DecodeStream(
            std::as_bytes(std::span<const char>(*text)), frames);
        !read.ok()) {
      return read;
    }
    return frames;
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "append stream: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "append stream: out of memory");
  }
}

}  // namespace imce
