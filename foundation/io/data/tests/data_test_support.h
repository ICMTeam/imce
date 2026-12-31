// SPDX-License-Identifier: Apache-2.0
// Test helpers of foundation/io/data: a temporary directory removed at the
// end of the test, an independent builder of data file byte images (the
// layout of container.h written field by field, with the SHA-256 of
// foundation.io), byte helpers and a guard for the file-size limit.
#ifndef IMCE_FOUNDATION_IO_DATA_TESTS_DATA_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_IO_DATA_TESTS_DATA_TEST_SUPPORT_H_

#include <gtest/gtest.h>
#include <sys/resource.h>

#include <algorithm>
#include <bit>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

#include "imce/foundation/io/file.h"
#include "imce/foundation/io/sha256.h"

namespace imce::data_test {

/// The enumeration value of `E` with the underlying value `value`, also
/// one outside its enumerators (the inputs of the refusals under test).
template <typename E>
E Unnamed(std::underlying_type_t<E> value) {
  return std::bit_cast<E>(value);
}

/// A new directory under the system's temporary directory, removed with
/// everything in it when the object is destroyed.
class TemporaryDirectory {
 public:
  TemporaryDirectory() {
    std::string pattern =
        (std::filesystem::temp_directory_path() / "imce-dataio-XXXXXX")
            .string();
    // mkdtemp writes the name into the buffer.
    if (::mkdtemp(pattern.data()) != nullptr) {
      path_ = pattern;
    }
  }
  TemporaryDirectory(const TemporaryDirectory&) = delete;
  TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
  TemporaryDirectory(TemporaryDirectory&&) = delete;
  TemporaryDirectory& operator=(TemporaryDirectory&&) = delete;
  ~TemporaryDirectory() {
    if (!path_.empty()) {
      std::error_code ignored;
      std::filesystem::permissions(path_, std::filesystem::perms::owner_all,
                                   std::filesystem::perm_options::add, ignored);
      std::filesystem::remove_all(path_, ignored);
    }
  }

  [[nodiscard]] const std::filesystem::path& path() const { return path_; }

  /// The sorted names of the entries of the directory.
  [[nodiscard]] std::vector<std::string> Names() const {
    std::vector<std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(path_)) {
      names.push_back(entry.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names;
  }

 private:
  std::filesystem::path path_;
};

/// Builds a data file image field by field, little-endian.
class ImageBuilder {
 public:
  ImageBuilder& U8(std::uint8_t v) {
    bytes_.push_back(static_cast<std::byte>(v));
    return *this;
  }
  ImageBuilder& U32(std::uint32_t v) { return Le(v, 4); }
  ImageBuilder& U64(std::uint64_t v) { return Le(v, 8); }
  ImageBuilder& I64(std::int64_t v) {
    return Le(static_cast<std::uint64_t>(v), 8);
  }
  ImageBuilder& Text(std::string_view text) {
    for (const char c : text) {
      bytes_.push_back(static_cast<std::byte>(c));
    }
    return *this;
  }
  /// A u32 length and the text.
  ImageBuilder& Name(std::string_view text) {
    U32(static_cast<std::uint32_t>(text.size()));
    return Text(text);
  }
  ImageBuilder& Bytes(std::span<const std::byte> bytes) {
    bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
    return *this;
  }
  /// The header of version 1 with `kind` and counts; the length is filled in
  /// by Finish() unless `length` is given.
  ImageBuilder& Header(std::uint32_t kind, std::uint32_t attributes,
                       std::uint32_t datasets) {
    for (const unsigned m :
         {0x89U, 0x49U, 0x4DU, 0x43U, 0x45U, 0x0DU, 0x0AU, 0x1AU}) {
      U8(static_cast<std::uint8_t>(m));
    }
    U32(1).U32(0x01020304U).U32(kind).U32(0).U32(attributes).U32(datasets);
    return U64(0);
  }
  /// Sets the length field (unless `keep_length`) and appends the SHA-256
  /// of everything before the trailer.
  std::vector<std::byte> Finish(bool keep_length = false) {
    if (!keep_length) {
      SetU64(32, bytes_.size() + 32);
    }
    const Sha256Digest digest =
        ComputeSha256(std::span<const std::byte>(bytes_));
    bytes_.insert(bytes_.end(), digest.begin(), digest.end());
    return bytes_;
  }
  void SetU64(std::size_t at, std::uint64_t v) {
    for (std::size_t i = 0; i < 8; ++i) {
      bytes_[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFFU);
    }
  }
  [[nodiscard]] std::vector<std::byte>& bytes() { return bytes_; }

 private:
  ImageBuilder& Le(std::uint64_t v, int count) {
    for (int i = 0; i < count; ++i) {
      bytes_.push_back(static_cast<std::byte>((v >> (8 * i)) & 0xFFU));
    }
    return *this;
  }
  std::vector<std::byte> bytes_;
};

/// Bytes from hexadecimal text (no separators).
inline std::vector<std::byte> FromHex(std::string_view hex) {
  std::vector<std::byte> bytes;
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
    bytes.push_back(static_cast<std::byte>(
        std::stoul(std::string(hex.substr(i, 2)), nullptr, 16)));
  }
  return bytes;
}

/// Writes raw bytes to a file (test fixtures, not the code under test).
inline void WriteRaw(const std::filesystem::path& path,
                     std::span<const std::byte> bytes) {
  const std::string_view text(reinterpret_cast<const char*>(bytes.data()),
                              bytes.size());
  ASSERT_TRUE(WriteTextFile(path, text).ok()) << path;
}

/// Reads a whole file as bytes.
inline std::vector<std::byte> ReadRaw(const std::filesystem::path& path) {
  const Result<std::string> text = ReadTextFile(path, std::size_t{1} << 30U);
  EXPECT_TRUE(text.ok()) << path;
  if (!text.ok()) {
    return {};
  }
  const auto bytes = std::as_bytes(std::span<const char>(*text));
  return {bytes.begin(), bytes.end()};
}

/// Limits the size of files this process writes to `bytes` (RLIMIT_FSIZE,
/// with SIGXFSZ ignored, so an over-long write fails with EFBIG) until the
/// object is destroyed.
class FileSizeLimit {
 public:
  explicit FileSizeLimit(std::uint64_t bytes) {
    previous_handler_ = std::signal(SIGXFSZ, SIG_IGN);
    ok_ = ::getrlimit(RLIMIT_FSIZE, &previous_) == 0;
    rlimit limit = previous_;
    limit.rlim_cur = static_cast<rlim_t>(bytes);
    ok_ = ok_ && ::setrlimit(RLIMIT_FSIZE, &limit) == 0;
  }
  FileSizeLimit(const FileSizeLimit&) = delete;
  FileSizeLimit& operator=(const FileSizeLimit&) = delete;
  FileSizeLimit(FileSizeLimit&&) = delete;
  FileSizeLimit& operator=(FileSizeLimit&&) = delete;
  ~FileSizeLimit() {
    static_cast<void>(::setrlimit(RLIMIT_FSIZE, &previous_));
    static_cast<void>(std::signal(SIGXFSZ, previous_handler_));
  }
  [[nodiscard]] bool ok() const { return ok_; }

 private:
  rlimit previous_{};
  void (*previous_handler_)(int) = nullptr;
  bool ok_ = false;
};

}  // namespace imce::data_test

#endif  // IMCE_FOUNDATION_IO_DATA_TESTS_DATA_TEST_SUPPORT_H_
