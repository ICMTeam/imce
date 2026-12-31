// SPDX-License-Identifier: Apache-2.0
// Tests of append_stream.h: the byte layout, appending across reopenings,
// the named refusals of the reader, torn last frames and failed appends.
#include "imce/foundation/io/data/append_stream.h"

#include <gtest/gtest.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "data_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

namespace imce {
namespace {

using data_test::FromHex;
using data_test::TemporaryDirectory;

constexpr std::size_t kLimit = std::size_t{1} << 20U;

// The stream header written by hand: magic, version 1, byte-order mark.
constexpr std::string_view kHeaderHex = "89494d43530d0a1a0100000004030201";

DataFile Frame(std::int64_t step) {
  DataFile file;
  DataAttribute attribute;
  attribute.name = "step";
  attribute.integer = step;
  file.attributes.push_back(attribute);
  const std::array<double, 2> values = {static_cast<double>(step), -0.0};
  const std::array<std::int64_t, 1> two = {2};
  file.datasets.push_back(
      *MakeDataset("x", two, std::span<const double>(values)));
  return file;
}

TEST(AppendStream, LayoutIsHeaderThenLengthPrefixedDataFiles) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  Result<AppendStream> stream = CreateAppendStream(path);
  ASSERT_TRUE(stream.ok()) << stream.status().message();
  EXPECT_EQ(data_test::ReadRaw(path), FromHex(kHeaderHex));
  ASSERT_TRUE(stream->Append(Frame(7)).ok());
  ASSERT_TRUE(stream->Close().ok());
  std::vector<std::byte> expected = FromHex(kHeaderHex);
  const std::vector<std::byte> frame = *EncodeDataFile(Frame(7));
  for (std::size_t i = 0; i < 8; ++i) {
    expected.push_back(
        static_cast<std::byte>((frame.size() >> (8 * i)) & 0xFFU));
  }
  expected.insert(expected.end(), frame.begin(), frame.end());
  EXPECT_EQ(data_test::ReadRaw(path), expected);
}

TEST(AppendStream, FramesAccumulateAcrossReopenings) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  {
    Result<AppendStream> stream = CreateAppendStream(path);
    ASSERT_TRUE(stream.ok());
    for (std::int64_t step = 0; step < 3; ++step) {
      ASSERT_TRUE(stream->Append(Frame(step)).ok());
    }
    EXPECT_EQ(stream->frames(), 3);
  }
  Result<AppendStream> reopened = OpenAppendStream(path, kLimit);
  ASSERT_TRUE(reopened.ok()) << reopened.status().message();
  EXPECT_EQ(reopened->frames(), 3);
  ASSERT_TRUE(reopened->Append(Frame(3)).ok());
  AppendStream moved = std::move(*reopened);
  EXPECT_FALSE(reopened->is_open());
  ASSERT_TRUE(moved.Append(Frame(4)).ok());
  ASSERT_TRUE(moved.Close().ok());
  EXPECT_FALSE(moved.is_open());
  EXPECT_EQ(moved.Append(Frame(5)).code(), ErrorCode::kInvalidState);
  EXPECT_TRUE(moved.Close().ok());
  const Result<std::vector<DataFile>> frames = ReadAppendStream(path, kLimit);
  ASSERT_TRUE(frames.ok()) << frames.status().message();
  ASSERT_EQ(frames->size(), 5U);
  for (std::size_t i = 0; i < 5; ++i) {
    EXPECT_EQ(*EncodeDataFile((*frames)[i]),
              *EncodeDataFile(Frame(static_cast<std::int64_t>(i))));
  }
  // An empty stream reads as no frame.
  const std::filesystem::path empty = directory.path() / "e";
  ASSERT_TRUE(CreateAppendStream(empty).ok());
  const Result<std::vector<DataFile>> none = ReadAppendStream(empty, kLimit);
  ASSERT_TRUE(none.ok());
  EXPECT_TRUE(none->empty());
}

TEST(AppendStream, CreateRefusesAnExistingFile) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  ASSERT_TRUE(CreateAppendStream(path).ok());
  const Result<AppendStream> again = CreateAppendStream(path);
  EXPECT_EQ(again.status().code(), ErrorCode::kIo);
  EXPECT_EQ(again.status().native_code(), EEXIST);
  EXPECT_EQ(data_test::ReadRaw(path), FromHex(kHeaderHex));
  EXPECT_EQ(CreateAppendStream("").status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(CreateAppendStream(std::string("a\0b", 3)).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(CreateAppendStream(directory.path() / "no" / "s").status().code(),
            ErrorCode::kIo);
  EXPECT_EQ(directory.Names(), std::vector<std::string>{"s"});
}

// A valid stream of two frames.
std::vector<std::byte> TwoFrames(const std::filesystem::path& path) {
  Result<AppendStream> stream = CreateAppendStream(path);
  EXPECT_TRUE(stream.ok());
  EXPECT_TRUE(stream->Append(Frame(1)).ok());
  EXPECT_TRUE(stream->Append(Frame(2)).ok());
  EXPECT_TRUE(stream->Close().ok());
  return data_test::ReadRaw(path);
}

TEST(AppendStream, ReaderRefusesEachDefectByName) {
  using enum ErrorCode;
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  const std::vector<std::byte> good = TwoFrames(path);
  const std::size_t first_frame = 8 + EncodeDataFile(Frame(1))->size();
  struct Case {
    std::string label;
    std::vector<std::byte> bytes;
    ErrorCode code;
    std::string message;
  };
  const auto with = [&good](std::size_t at, std::uint8_t value) {
    std::vector<std::byte> bytes = good;
    bytes[at] = static_cast<std::byte>(value);
    return bytes;
  };
  const auto prefix = [&good](std::size_t n) {
    return std::vector<std::byte>(
        good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n));
  };
  std::vector<Case> cases = {
      {"empty", {}, kEndOfFile, "append stream: truncated header"},
      {"7 bytes", prefix(7), kEndOfFile, "append stream: truncated header"},
      {"magic", with(4, 0x45), kEncoding, "append stream: bad magic"},
      {"15 bytes", prefix(15), kEndOfFile, "append stream: truncated header"},
      {"version 2", with(8, 2), kVersion, "append stream: unsupported version"},
      {"foreign order",
       [&] {
         std::vector<std::byte> b = good;
         b[12] = std::byte{1};
         b[13] = std::byte{2};
         b[14] = std::byte{3};
         b[15] = std::byte{4};
         return b;
       }(),
       kEncoding, "append stream: foreign byte order"},
      {"bad mark", with(12, 5), kEncoding,
       "append stream: bad byte-order mark"},
      {"length cut", prefix(16 + 5), kEndOfFile,
       "append stream: truncated frame"},
      {"frame cut", prefix(16 + 8 + 10), kEndOfFile,
       "append stream: truncated frame"},
      {"second frame cut", prefix(good.size() - 1), kEndOfFile,
       "append stream: truncated frame"},
      {"second length cut", prefix(16 + first_frame + 3), kEndOfFile,
       "append stream: truncated frame"},
      {"frame length 71",
       [&] {
         std::vector<std::byte> b = FromHex(kHeaderHex);
         const std::vector<std::byte> length = FromHex("4700000000000000");
         b.insert(b.end(), length.begin(), length.end());
         b.resize(b.size() + 71);
         return b;
       }(),
       kEncoding, "append stream: frame length below minimum"},
      {"frame byte", with(16 + 8 + 50, 0xEE), kEncoding,
       "data file: checksum mismatch"},
      {"frame magic", with(16 + 8, 0), kEncoding, "data file: bad magic"},
  };
  ASSERT_TRUE(ReadAppendStream(path, kLimit).ok());
  for (const Case& c : cases) {
    data_test::WriteRaw(path, c.bytes);
    const Result<std::vector<DataFile>> frames = ReadAppendStream(path, kLimit);
    ASSERT_FALSE(frames.ok()) << c.label;
    EXPECT_EQ(frames.status().code(), c.code) << c.label;
    EXPECT_EQ(frames.status().message(), c.message) << c.label;
    // Opening for appending refuses alike and leaves the file unchanged.
    const Result<AppendStream> opened = OpenAppendStream(path, kLimit);
    EXPECT_EQ(opened.status().code(), c.code) << c.label;
    EXPECT_EQ(opened.status().message(), c.message) << c.label;
    EXPECT_EQ(data_test::ReadRaw(path), c.bytes) << c.label;
  }
  // Every cut inside the frames is refused as a truncated frame.
  for (std::size_t n = 17; n < good.size(); ++n) {
    if (n == 16 + first_frame) {
      continue;  // A whole first frame: a valid stream.
    }
    data_test::WriteRaw(path, prefix(n));
    const Result<std::vector<DataFile>> frames = ReadAppendStream(path, kLimit);
    ASSERT_FALSE(frames.ok()) << n;
    EXPECT_EQ(frames.status().message(), "append stream: truncated frame") << n;
  }
  data_test::WriteRaw(path, prefix(16 + first_frame));
  const Result<std::vector<DataFile>> one = ReadAppendStream(path, kLimit);
  ASSERT_TRUE(one.ok());
  EXPECT_EQ(one->size(), 1U);
  EXPECT_EQ(ReadAppendStream(path, 16 + first_frame - 1).status().code(),
            kOverflow);
}

// A failed write (stopped by the file-size limit) cuts the file back to its
// earlier length, so the stream stays readable and appendable.
TEST(AppendStream, FailedAppendLeavesTheEarlierFrames) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  Result<AppendStream> stream = CreateAppendStream(path);
  ASSERT_TRUE(stream.ok());
  ASSERT_TRUE(stream->Append(Frame(1)).ok());
  const std::vector<std::byte> before = data_test::ReadRaw(path);
  {
    const data_test::FileSizeLimit limit(before.size() + 20);
    ASSERT_TRUE(limit.ok());
    const Status failed = stream->Append(Frame(2));
    EXPECT_EQ(failed.code(), ErrorCode::kIo);
    EXPECT_EQ(failed.native_code(), EFBIG);
  }
  EXPECT_TRUE(stream->is_open());
  EXPECT_EQ(stream->frames(), 1);
  EXPECT_EQ(data_test::ReadRaw(path), before);
  ASSERT_TRUE(stream->Append(Frame(3)).ok());
  ASSERT_TRUE(stream->Close().ok());
  const Result<std::vector<DataFile>> frames = ReadAppendStream(path, kLimit);
  ASSERT_TRUE(frames.ok());
  ASSERT_EQ(frames->size(), 2U);
  EXPECT_EQ((*frames)[1].attributes[0].integer, 3);
  // An invalid frame is refused before anything is written.
  Result<AppendStream> reopened = OpenAppendStream(path, kLimit);
  ASSERT_TRUE(reopened.ok());
  DataFile invalid = Frame(4);
  invalid.datasets.push_back(invalid.datasets[0]);
  EXPECT_EQ(reopened->Append(invalid).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(reopened->frames(), 2);
  const std::vector<std::byte> after = data_test::ReadRaw(path);
  ASSERT_TRUE(reopened->Close().ok());
  EXPECT_EQ(data_test::ReadRaw(path), after);
}

}  // namespace
}  // namespace imce
