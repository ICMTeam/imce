// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:src/core/io.cc
#include "imce/foundation/io/file.h"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {
namespace internal_foundation_io_file {
namespace {

std::FILE* ToFile(void* handle) noexcept {
  return static_cast<std::FILE*>(handle);
}

Status SystemError(std::string_view message) noexcept {
  return Status(ErrorCode::kIo, message, "system",
                static_cast<std::int64_t>(errno));
}

Result<std::FILE*> OpenNativeFile(const std::filesystem::path& path,
                                  bool write) noexcept {
  // The C library would open the prefix before a NUL character.
  if (path.native().find('\0') != std::filesystem::path::string_type::npos) {
    return Status(ErrorCode::kInvalidArgument,
                  "the path holds a NUL character");
  }
  errno = 0;
  std::FILE* file = std::fopen(path.c_str(), write ? "wb" : "rb");
  if (file == nullptr) {
    return SystemError("the file cannot be opened");
  }
  return file;
}

}  // namespace
}  // namespace internal_foundation_io_file

ByteSource::~ByteSource() = default;
ByteSink::~ByteSink() = default;

Status ReadExact(ByteSource& source,
                 std::span<std::byte> destination) noexcept {
  std::size_t completed = 0;
  while (completed < destination.size()) {
    Result<std::size_t> count = source.ReadSome(destination.subspan(completed));
    if (!count.ok()) {
      return count.status();
    }
    if (*count == 0) {
      return Status(ErrorCode::kEndOfFile,
                    completed == 0 ? "the input ended before the read began"
                                   : "the input ended before the read was "
                                     "complete");
    }
    if (*count > destination.size() - completed) {
      return Status(ErrorCode::kInternal,
                    "the source reported more bytes than requested");
    }
    completed += *count;
  }
  return Status::Ok();
}

Status WriteAll(ByteSink& sink, std::span<const std::byte> source) noexcept {
  std::size_t completed = 0;
  while (completed < source.size()) {
    Result<std::size_t> count = sink.WriteSome(source.subspan(completed));
    if (!count.ok()) {
      return count.status();
    }
    if (*count == 0) {
      return Status(ErrorCode::kIo, "the sink made no progress");
    }
    if (*count > source.size() - completed) {
      return Status(ErrorCode::kInternal,
                    "the sink reported more bytes than requested");
    }
    completed += *count;
  }
  return Status::Ok();
}

namespace internal_foundation_io_file {
/// Constructs a File from an open handle for OpenFileForRead() and
/// OpenFileForWrite().
struct FileAccess {
  static File Make(std::FILE* handle, bool readable, bool writable) noexcept {
    return {handle, readable, writable};
  }
};
}  // namespace internal_foundation_io_file

Result<File> OpenFileForRead(const std::filesystem::path& path) noexcept {
  Result<std::FILE*> file =
      internal_foundation_io_file::OpenNativeFile(path, false);
  if (!file.ok()) {
    return file.status();
  }
  return internal_foundation_io_file::FileAccess::Make(*file, true, false);
}

Result<File> OpenFileForWrite(const std::filesystem::path& path) noexcept {
  Result<std::FILE*> file =
      internal_foundation_io_file::OpenNativeFile(path, true);
  if (!file.ok()) {
    return file.status();
  }
  return internal_foundation_io_file::FileAccess::Make(*file, false, true);
}

File::File(void* handle, bool readable, bool writable) noexcept
    : handle_(handle), readable_(readable), writable_(writable) {}

File::File(File&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)),
      readable_(std::exchange(other.readable_, false)),
      writable_(std::exchange(other.writable_, false)) {}

File& File::operator=(File&& other) noexcept {
  if (this != &other) {
    IMCE_ASSERT_MESSAGE(!is_open(),
                        "close an open File before move-assigning to it");
    handle_ = std::exchange(other.handle_, nullptr);
    readable_ = std::exchange(other.readable_, false);
    writable_ = std::exchange(other.writable_, false);
  }
  return *this;
}

File::~File() {
  if (is_open()) {
    static_cast<void>(
        std::fclose(internal_foundation_io_file::ToFile(handle_)));
  }
}

Result<std::size_t> File::ReadSome(std::span<std::byte> destination) noexcept {
  if (destination.empty()) {
    return std::size_t{0};
  }
  if (!is_open() || !readable_) {
    return Status(ErrorCode::kInvalidState, "the file is not open for reading");
  }
  std::FILE* file = internal_foundation_io_file::ToFile(handle_);
  // The error indicator of an earlier failure is cleared, so that it
  // describes this read only.
  std::clearerr(file);
  errno = 0;
  const std::size_t count =
      std::fread(destination.data(), 1, destination.size(), file);
  // A read can fail after transferring some bytes; the failure is reported
  // with its errno rather than the partial count.
  if (std::ferror(file) != 0) {
    return internal_foundation_io_file::SystemError("the file read failed");
  }
  return count;
}

Result<std::size_t> File::WriteSome(
    std::span<const std::byte> source) noexcept {
  if (source.empty()) {
    return std::size_t{0};
  }
  if (!is_open() || !writable_) {
    return Status(ErrorCode::kInvalidState, "the file is not open for writing");
  }
  std::FILE* file = internal_foundation_io_file::ToFile(handle_);
  std::clearerr(file);
  errno = 0;
  const std::size_t count = std::fwrite(source.data(), 1, source.size(), file);
  // As for reads, a failure after a partial transfer is reported.
  if (count == 0 || std::ferror(file) != 0) {
    return internal_foundation_io_file::SystemError("the file write failed");
  }
  return count;
}

Status File::Flush() noexcept {
  if (!is_open() || !writable_) {
    return Status(ErrorCode::kInvalidState, "the file is not open for writing");
  }
  errno = 0;
  if (std::fflush(internal_foundation_io_file::ToFile(handle_)) != 0) {
    return internal_foundation_io_file::SystemError("the file flush failed");
  }
  return Status::Ok();
}

Status File::Close() noexcept {
  if (!is_open()) {
    return Status::Ok();
  }
  std::FILE* file = internal_foundation_io_file::ToFile(handle_);
  handle_ = nullptr;
  readable_ = false;
  writable_ = false;
  errno = 0;
  if (std::fclose(file) != 0) {
    return internal_foundation_io_file::SystemError("the file close failed");
  }
  return Status::Ok();
}

Result<std::string> ReadTextFile(const std::filesystem::path& path,
                                 std::size_t maximum_bytes) noexcept {
  Result<File> file = OpenFileForRead(path);
  if (!file.ok()) {
    return file.status();
  }
  std::string output;
  constexpr std::size_t kChunkSize = 4096;
  std::array<std::byte, kChunkSize> chunk{};
  while (true) {
    const std::size_t remaining = maximum_bytes - output.size();
    // One byte more than allowed is requested, so that a file longer than
    // the limit is seen.
    const std::size_t request =
        remaining < chunk.size() ? remaining + 1U : chunk.size();
    Result<std::size_t> count =
        file->ReadSome(std::span<std::byte>(chunk).first(request));
    if (!count.ok()) {
      return count.status();
    }
    if (*count == 0) {
      break;
    }
    if (*count > remaining) {
      return Status(ErrorCode::kOverflow,
                    "the file is larger than the size limit");
    }
    try {
      output.append(reinterpret_cast<const char*>(chunk.data()), *count);
    } catch (const std::bad_alloc&) {
      return Status(ErrorCode::kAllocation,
                    "the contents of the file cannot be held");
    } catch (const std::length_error&) {
      return Status(ErrorCode::kAllocation,
                    "the contents of the file cannot be held");
    }
  }
  if (Status closed = file->Close(); !closed.ok()) {
    return closed;
  }
  return output;
}

Status WriteTextFile(const std::filesystem::path& path,
                     std::string_view text) noexcept {
  Result<File> file = OpenFileForWrite(path);
  if (!file.ok()) {
    return file.status();
  }
  const auto bytes = std::as_bytes(std::span(text.data(), text.size()));
  if (Status written = WriteAll(*file, bytes); !written.ok()) {
    return written;
  }
  if (Status flushed = file->Flush(); !flushed.ok()) {
    return flushed;
  }
  return file->Close();
}

}  // namespace imce
