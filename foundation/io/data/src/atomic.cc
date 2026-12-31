// SPDX-License-Identifier: Apache-2.0
// WriteFileAtomically() and WriteDataFile() of container.h.
#include <fcntl.h>
#include <unistd.h>

#include <atomic>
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
#include <vector>

#include "data_text.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

namespace imce {
namespace internal_foundation_io_data {
namespace {

// Distinguishes the temporary names of one process.
std::atomic<std::uint64_t> temporary_counter{0};

constexpr int kNameAttempts = 100;

// Flushes the directory holding `path`, so that a rename in it persists.
int SyncDirectory(const std::filesystem::path& directory) noexcept {
  const int descriptor =
      ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (descriptor < 0) {
    return errno;
  }
  const int synced = ::fsync(descriptor) == 0 ? 0 : errno;
  const int closed = ::close(descriptor) == 0 ? 0 : errno;
  return synced != 0 ? synced : closed;
}

// Creates a new file next to `path`, returning its descriptor and name.
Status CreateTemporary(const std::filesystem::path& path, int& descriptor,
                       std::string& name) {
  for (int attempt = 0; attempt < kNameAttempts; ++attempt) {
    name = path.native();
    name += ".imce-tmp-";
    AppendInteger(name, static_cast<std::int64_t>(::getpid()));
    name += '-';
    AppendInteger(name, static_cast<std::int64_t>(temporary_counter.fetch_add(
                            1, std::memory_order_relaxed)));
    descriptor =
        ::open(name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (descriptor >= 0) {
      return Status::Ok();
    }
    if (errno != EEXIST) {
      return SystemError("the temporary file cannot be created", errno);
    }
  }
  return SystemError("no free temporary file name", EEXIST);
}

Status WriteAtomically(const std::filesystem::path& path,
                       std::span<const std::byte> bytes) {
  int descriptor = -1;
  std::string temporary;
  if (Status created = CreateTemporary(path, descriptor, temporary);
      !created.ok()) {
    return created;
  }
  if (descriptor < 0) {  // Not reached: CreateTemporary() succeeded.
    return SystemError("the temporary file cannot be created", EBADF);
  }
  int error = WriteFully(descriptor, bytes);
  const char* step = "the temporary file cannot be written";
  if (error == 0 && ::fsync(descriptor) != 0) {
    error = errno;
    step = "the temporary file cannot be flushed";
  }
  if (::close(descriptor) != 0 && error == 0) {
    error = errno;
    step = "the temporary file cannot be closed";
  }
  if (error == 0 && std::rename(temporary.c_str(), path.c_str()) != 0) {
    error = errno;
    step = "the file cannot be replaced";
  }
  if (error != 0) {
    static_cast<void>(::unlink(temporary.c_str()));
    return SystemError(step, error);
  }
  std::filesystem::path directory = path.parent_path();
  if (directory.empty()) {
    directory = ".";
  }
  if (const int synced = SyncDirectory(directory); synced != 0) {
    return SystemError("the directory cannot be flushed", synced);
  }
  return Status::Ok();
}

}  // namespace
}  // namespace internal_foundation_io_data

Status WriteFileAtomically(const std::filesystem::path& path,
                           std::span<const std::byte> bytes) noexcept {
  if (path.empty() || !path.has_filename()) {
    return Status(ErrorCode::kInvalidArgument, "the path has no file name");
  }
  if (path.native().find('\0') != std::string::npos) {
    return Status(ErrorCode::kInvalidArgument,
                  "the path holds a NUL character");
  }
  try {
    return internal_foundation_io_data::WriteAtomically(path, bytes);
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "out of memory");
  }
}

Status WriteDataFile(const std::filesystem::path& path,
                     const DataFile& file) noexcept {
  Result<std::vector<std::byte>> bytes = EncodeDataFile(file);
  if (!bytes.ok()) {
    return bytes.status();
  }
  return WriteFileAtomically(path, *bytes);
}

}  // namespace imce
