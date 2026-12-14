// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/core/io_test.cc
#include "imce/foundation/io/file.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {
namespace {

static_assert(!std::is_copy_constructible_v<File>);
static_assert(!std::is_copy_assignable_v<File>);
static_assert(std::is_nothrow_move_constructible_v<File>);
static_assert(std::is_nothrow_move_assignable_v<File>);
static_assert(std::is_nothrow_destructible_v<File>);
static_assert(noexcept(std::declval<File&>().Close()));
static_assert(LittleEndianScalar<std::int8_t> && LittleEndianScalar<double>);
static_assert(!LittleEndianScalar<bool> && !LittleEndianScalar<const int> &&
              !LittleEndianScalar<volatile double> &&
              !LittleEndianScalar<long double>);

class PartialSource final : public ByteSource {
 public:
  PartialSource(std::vector<std::byte> bytes, std::size_t maximum_chunk)
      : bytes_(std::move(bytes)), maximum_chunk_(maximum_chunk) {}

  Result<std::size_t> ReadSome(
      std::span<std::byte> destination) noexcept override {
    ++calls_;
    if (fail_after_.has_value() && position_ >= *fail_after_) {
      return Status(ErrorCode::kIo, "injected source failure");
    }
    const std::size_t count = std::min(
        {destination.size(), maximum_chunk_, bytes_.size() - position_});
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(position_), count,
                destination.begin());
    position_ += count;
    return count;
  }

  void FailAfter(std::size_t position) { fail_after_ = position; }
  [[nodiscard]] int calls() const noexcept { return calls_; }

 private:
  std::vector<std::byte> bytes_;
  std::size_t maximum_chunk_;
  std::size_t position_ = 0;
  std::optional<std::size_t> fail_after_;
  int calls_ = 0;
};

class PartialSink final : public ByteSink {
 public:
  explicit PartialSink(std::size_t maximum_chunk)
      : maximum_chunk_(maximum_chunk) {}

  Result<std::size_t> WriteSome(
      std::span<const std::byte> source) noexcept override {
    ++calls_;
    if (zero_progress_) {
      return std::size_t{0};
    }
    if (fail_after_.has_value() && bytes_.size() >= *fail_after_) {
      return Status(ErrorCode::kIo, "injected sink failure");
    }
    const std::size_t count = std::min(source.size(), maximum_chunk_);
    bytes_.insert(bytes_.end(), source.begin(),
                  source.begin() + static_cast<std::ptrdiff_t>(count));
    return count;
  }

  void FailAfter(std::size_t position) { fail_after_ = position; }
  void SetZeroProgress() { zero_progress_ = true; }
  [[nodiscard]] const std::vector<std::byte>& bytes() const noexcept {
    return bytes_;
  }
  [[nodiscard]] int calls() const noexcept { return calls_; }

 private:
  std::size_t maximum_chunk_;
  std::vector<std::byte> bytes_;
  std::optional<std::size_t> fail_after_;
  bool zero_progress_ = false;
  int calls_ = 0;
};

class OverreportingSource final : public ByteSource {
 public:
  Result<std::size_t> ReadSome(
      std::span<std::byte> destination) noexcept override {
    return destination.size() + 1U;
  }
};

class OverreportingSink final : public ByteSink {
 public:
  Result<std::size_t> WriteSome(
      std::span<const std::byte> source) noexcept override {
    return source.size() + 1U;
  }
};

std::vector<std::byte> Bytes(std::string_view text) {
  const auto span = std::as_bytes(std::span(text.data(), text.size()));
  return {span.begin(), span.end()};
}

TEST(ReadExact, ReadsAcrossPartialReads) {
  const std::vector<std::byte> expected = Bytes("abcdef");
  PartialSource source(expected, 2);
  std::array<std::byte, 6> destination{};
  ASSERT_TRUE(ReadExact(source, std::span<std::byte>(destination)).ok());
  EXPECT_TRUE(std::ranges::equal(destination, expected));
  EXPECT_EQ(source.calls(), 3);
}

TEST(ReadExact, EmptyDestinationDoesNotRead) {
  PartialSource source(Bytes("abcdef"), 2);
  EXPECT_TRUE(ReadExact(source, std::span<std::byte>()).ok());
  EXPECT_EQ(source.calls(), 0);
}

TEST(ReadExact, ReportsEndOfFile) {
  PartialSource empty_source({}, 2);
  std::array<std::byte, 1> one_byte{};
  EXPECT_EQ(ReadExact(empty_source, std::span<std::byte>(one_byte)).code(),
            ErrorCode::kEndOfFile);
  PartialSource short_source(Bytes("ab"), 1);
  std::array<std::byte, 3> three_bytes{};
  EXPECT_EQ(ReadExact(short_source, std::span<std::byte>(three_bytes)).code(),
            ErrorCode::kEndOfFile);
}

TEST(ReadExact, PassesOnSourceFailure) {
  PartialSource source(Bytes("abcdef"), 2);
  source.FailAfter(2);
  std::array<std::byte, 6> destination{};
  EXPECT_EQ(ReadExact(source, std::span<std::byte>(destination)).code(),
            ErrorCode::kIo);
}

TEST(ReadExact, RefusesOverreportingSource) {
  OverreportingSource source;
  std::array<std::byte, 1> one_byte{};
  EXPECT_EQ(ReadExact(source, std::span<std::byte>(one_byte)).code(),
            ErrorCode::kInternal);
}

TEST(WriteAll, WritesAcrossPartialWrites) {
  const std::vector<std::byte> expected = Bytes("abcdef");
  PartialSink sink(2);
  ASSERT_TRUE(WriteAll(sink, std::span<const std::byte>(expected)).ok());
  EXPECT_EQ(sink.bytes(), expected);
  EXPECT_EQ(sink.calls(), 3);
}

TEST(WriteAll, EmptySourceDoesNotWrite) {
  PartialSink sink(2);
  EXPECT_TRUE(WriteAll(sink, std::span<const std::byte>()).ok());
  EXPECT_EQ(sink.calls(), 0);
}

TEST(WriteAll, RefusesNoProgressFailureAndOverreporting) {
  const std::vector<std::byte> bytes = Bytes("abcdef");
  PartialSink no_progress(2);
  no_progress.SetZeroProgress();
  EXPECT_EQ(WriteAll(no_progress, std::span<const std::byte>(bytes)).code(),
            ErrorCode::kIo);
  PartialSink failing(2);
  failing.FailAfter(2);
  EXPECT_EQ(WriteAll(failing, std::span<const std::byte>(bytes)).code(),
            ErrorCode::kIo);
  OverreportingSink overreporting;
  EXPECT_EQ(WriteAll(overreporting, std::span<const std::byte>(bytes)).code(),
            ErrorCode::kInternal);
}

template <typename T>
void ExpectRoundTrip(T value) {
  std::array<std::byte, sizeof(T)> encoded{};
  ASSERT_TRUE(EncodeLittleEndian(value, std::span<std::byte>(encoded)).ok());
  const Result<T> decoded =
      DecodeLittleEndian<T>(std::span<const std::byte>(encoded));
  ASSERT_TRUE(decoded.ok());
  if constexpr (std::floating_point<T>) {
    using Bits =
        std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
    EXPECT_EQ(std::bit_cast<Bits>(*decoded), std::bit_cast<Bits>(value));
  } else {
    EXPECT_EQ(*decoded, value);
  }
}

TEST(LittleEndian, EncodesLowByteFirst) {
  std::array<std::byte, 2> encoded{};
  ASSERT_TRUE(
      EncodeLittleEndian(std::uint16_t{0x1234}, std::span<std::byte>(encoded))
          .ok());
  EXPECT_EQ(encoded[0], std::byte{0x34});
  EXPECT_EQ(encoded[1], std::byte{0x12});
  std::array<std::byte, 4> one_float{};
  ASSERT_TRUE(EncodeLittleEndian(1.0F, std::span<std::byte>(one_float)).ok());
  const std::array<std::byte, 4> expected_float = {
      std::byte{0x00}, std::byte{0x00}, std::byte{0x80}, std::byte{0x3f}};
  EXPECT_EQ(one_float, expected_float);
}

TEST(LittleEndian, RoundTripsEveryScalar) {
  ExpectRoundTrip(std::int8_t{-2});
  ExpectRoundTrip(std::uint8_t{250});
  ExpectRoundTrip(std::int16_t{-1234});
  ExpectRoundTrip(std::uint16_t{54321});
  ExpectRoundTrip(std::int32_t{-1234567});
  ExpectRoundTrip(std::uint32_t{3456789012U});
  ExpectRoundTrip(std::numeric_limits<std::int64_t>::min());
  ExpectRoundTrip(std::numeric_limits<std::uint64_t>::max());
  ExpectRoundTrip(-0.0F);
  ExpectRoundTrip(1.0F);
  ExpectRoundTrip(-0.0);
  ExpectRoundTrip(1.0);
  ExpectRoundTrip(std::numeric_limits<double>::quiet_NaN());
}

TEST(LittleEndian, RefusesWrongSizeWithoutWriting) {
  std::array<std::byte, 3> wrong_size = {std::byte{0x5a}, std::byte{0x5a},
                                         std::byte{0x5a}};
  EXPECT_EQ(
      EncodeLittleEndian(std::uint16_t{1}, std::span<std::byte>(wrong_size))
          .code(),
      ErrorCode::kEncoding);
  EXPECT_TRUE(std::ranges::all_of(
      wrong_size, [](std::byte value) { return value == std::byte{0x5a}; }));
  EXPECT_EQ(
      DecodeLittleEndian<std::uint32_t>(std::span<const std::byte>(wrong_size))
          .status()
          .code(),
      ErrorCode::kEncoding);
}

// A scratch file in the system's temporary directory, removed on
// destruction.
class ScratchPath {
 public:
  explicit ScratchPath(std::string_view name)
      : path_(std::filesystem::temp_directory_path() /
              ("imce foundation io " + std::to_string(::getpid()) + " " +
               std::string(name))) {
    std::error_code ignored;
    std::filesystem::remove(path_, ignored);
  }
  ScratchPath(const ScratchPath&) = delete;
  ScratchPath& operator=(const ScratchPath&) = delete;
  ScratchPath(ScratchPath&&) = delete;
  ScratchPath& operator=(ScratchPath&&) = delete;
  ~ScratchPath() {
    std::error_code ignored;
    std::filesystem::remove(path_, ignored);
  }
  [[nodiscard]] const std::filesystem::path& path() const noexcept {
    return path_;
  }

 private:
  std::filesystem::path path_;
};

TEST(TextFile, RoundTripsAndLimitsSize) {
  const ScratchPath scratch("text file.txt");
  const ScratchPath empty("empty file.txt");
  const std::string text = "portable\ntext\n";
  ASSERT_TRUE(WriteTextFile(scratch.path(), text).ok());
  const Result<std::string> read = ReadTextFile(scratch.path(), text.size());
  ASSERT_TRUE(read.ok());
  EXPECT_EQ(*read, text);
  EXPECT_EQ(ReadTextFile(scratch.path(), text.size() - 1U).status().code(),
            ErrorCode::kOverflow);
  ASSERT_TRUE(WriteTextFile(empty.path(), "").ok());
  const Result<std::string> read_empty = ReadTextFile(empty.path(), 0);
  ASSERT_TRUE(read_empty.ok());
  EXPECT_TRUE(read_empty->empty());
}

TEST(File, ModesMovesAndClose) {
  const ScratchPath first("first file.txt");
  const ScratchPath second("second file.txt");
  ASSERT_TRUE(WriteTextFile(first.path(), "portable\n").ok());

  Result<File> reader = OpenFileForRead(first.path());
  ASSERT_TRUE(reader.ok());
  EXPECT_TRUE(reader->readable());
  EXPECT_FALSE(reader->writable());
  const std::vector<std::byte> bytes = Bytes("x");
  EXPECT_EQ(
      reader->WriteSome(std::span<const std::byte>(bytes)).status().code(),
      ErrorCode::kInvalidState);
  EXPECT_EQ(reader->Flush().code(), ErrorCode::kInvalidState);

  File moved_reader(std::move(*reader));
  EXPECT_TRUE(moved_reader.is_open());
  // A moved-from File is closed; the test reads that state.
  // NOLINTNEXTLINE(bugprone-use-after-move)
  EXPECT_FALSE(reader->is_open());
  EXPECT_TRUE(moved_reader.Close().ok());
  EXPECT_TRUE(moved_reader.Close().ok());
  std::array<std::byte, 1> byte{};
  EXPECT_EQ(moved_reader.ReadSome(byte).status().code(),
            ErrorCode::kInvalidState);

  Result<File> first_writer = OpenFileForWrite(first.path());
  Result<File> second_writer = OpenFileForWrite(second.path());
  ASSERT_TRUE(first_writer.ok());
  ASSERT_TRUE(second_writer.ok());
  ASSERT_TRUE(first_writer->Close().ok());
  *first_writer = std::move(*second_writer);
  EXPECT_TRUE(first_writer->is_open());
  // A moved-from File is closed; the test reads that state.
  // NOLINTNEXTLINE(bugprone-use-after-move)
  EXPECT_FALSE(second_writer->is_open());
  EXPECT_EQ(first_writer->ReadSome(byte).status().code(),
            ErrorCode::kInvalidState);
  EXPECT_TRUE(first_writer->Close().ok());
}

// The C library would open the part before a NUL character; the path is
// refused and the file of that prefix is untouched.
TEST(File, PathWithNulIsRefused) {
  const ScratchPath prefix("prefix");
  ASSERT_TRUE(WriteTextFile(prefix.path(), "kept").ok());
  const std::filesystem::path with_nul(prefix.path().native() +
                                       std::string("\0suffix", 7));
  EXPECT_EQ(OpenFileForRead(with_nul).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(OpenFileForWrite(with_nul).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(WriteTextFile(with_nul, "lost").code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ReadTextFile(with_nul, 16).status().code(),
            ErrorCode::kInvalidArgument);
  const Result<std::string> kept = ReadTextFile(prefix.path(), 16);
  ASSERT_TRUE(kept.ok());
  EXPECT_EQ(*kept, "kept");
}

// /dev/full refuses every write with ENOSPC; a write larger than the stream
// buffer reaches it within WriteSome.
TEST(File, WriteFailureKeepsErrno) {
  const std::filesystem::path full = "/dev/full";
  if (!std::filesystem::exists(full)) {
    GTEST_SKIP() << "no /dev/full";
  }
  Result<File> file = OpenFileForWrite(full);
  ASSERT_TRUE(file.ok());
  const std::vector<std::byte> bytes(std::size_t{1} << 20U, std::byte{1});
  const Result<std::size_t> written =
      file->WriteSome(std::span<const std::byte>(bytes));
  ASSERT_FALSE(written.ok());
  EXPECT_EQ(written.status().code(), ErrorCode::kIo);
  EXPECT_EQ(written.status().native_code(), ENOSPC);
  // A later write that the stream buffers succeeds: the earlier failure does
  // not stay with the file.
  const std::array<std::byte, 1> one{std::byte{2}};
  const Result<std::size_t> buffered =
      file->WriteSome(std::span<const std::byte>(one));
  ASSERT_TRUE(buffered.ok());
  EXPECT_EQ(*buffered, 1U);
  // Closing flushes that byte, which /dev/full refuses.
  const Status closed = file->Close();
  EXPECT_EQ(closed.code(), ErrorCode::kIo);
  EXPECT_EQ(closed.native_code(), ENOSPC);
}

// Reading a directory opened as a file fails with EISDIR.
TEST(File, ReadFailureKeepsErrno) {
  Result<File> file = OpenFileForRead(std::filesystem::temp_directory_path());
  if (!file.ok()) {
    GTEST_SKIP() << "the directory cannot be opened as a file here";
  }
  std::array<std::byte, 16> bytes{};
  const Result<std::size_t> read = file->ReadSome(bytes);
  ASSERT_FALSE(read.ok());
  EXPECT_EQ(read.status().code(), ErrorCode::kIo);
  EXPECT_EQ(read.status().native_code(), EISDIR);
  // A second read reports its own failure, with its own errno.
  const Result<std::size_t> again = file->ReadSome(bytes);
  ASSERT_FALSE(again.ok());
  EXPECT_EQ(again.status().native_code(), EISDIR);
  EXPECT_TRUE(file->Close().ok());
}

TEST(File, MissingFileIsAnIoFailure) {
  const ScratchPath missing("missing file.txt");
  EXPECT_EQ(OpenFileForRead(missing.path()).status().code(), ErrorCode::kIo);
}

}  // namespace
}  // namespace imce
