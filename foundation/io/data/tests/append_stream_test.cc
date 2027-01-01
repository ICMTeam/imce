// SPDX-License-Identifier: Apache-2.0
// Tests of append_stream.h: the byte layout, appending across reopenings,
// the named refusals of the reader, torn last frames and failed appends.
#include "imce/foundation/io/data/append_stream.h"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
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

// The data file of Frame(step), built field by field from the layout of
// container.h (not by the encoder under test).
std::vector<std::byte> FrameImage(std::int64_t step) {
  data_test::ImageBuilder b;
  b.Header(4, 1, 1);
  b.Name("step").U32(1).I64(step);
  b.Name("x").U32(6).U32(1).U64(2).U64(16);
  b.U64(std::bit_cast<std::uint64_t>(static_cast<double>(step)));
  b.U64(UINT64_C(0x8000000000000000));
  return b.Finish();
}

// A stream image of the frames `steps`, built by hand.
std::vector<std::byte> StreamImage(std::initializer_list<std::int64_t> steps) {
  std::vector<std::byte> image = FromHex(kHeaderHex);
  for (const std::int64_t step : steps) {
    const std::vector<std::byte> frame = FrameImage(step);
    for (std::size_t i = 0; i < 8; ++i) {
      image.push_back(
          static_cast<std::byte>((frame.size() >> (8 * i)) & 0xFFU));
    }
    image.insert(image.end(), frame.begin(), frame.end());
  }
  return image;
}

// Checks that `file` holds the values of Frame(step), field by field.
void ExpectFrame(const DataFile& file, std::int64_t step) {
  EXPECT_EQ(file.kind, DataFileKind::kCollection);
  ASSERT_EQ(file.attributes.size(), 1U);
  EXPECT_EQ(file.attributes[0].name, "step");
  EXPECT_EQ(file.attributes[0].type, AttributeType::kInteger);
  EXPECT_EQ(file.attributes[0].integer, step);
  ASSERT_EQ(file.datasets.size(), 1U);
  EXPECT_EQ(file.datasets[0].name, "x");
  EXPECT_EQ(file.datasets[0].type, ElementType::kFloat64);
  EXPECT_EQ(file.datasets[0].extents, std::vector<std::int64_t>{2});
  std::vector<double> values;
  ASSERT_TRUE(DatasetValues(file.datasets[0], values).ok());
  ASSERT_EQ(values.size(), 2U);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(values[0]),
            std::bit_cast<std::uint64_t>(static_cast<double>(step)));
  EXPECT_EQ(std::bit_cast<std::uint64_t>(values[1]),
            UINT64_C(0x8000000000000000));
}

TEST(AppendStream, LayoutIsHeaderThenLengthPrefixedDataFiles) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  Result<AppendStream> stream = CreateAppendStream(path);
  ASSERT_TRUE(stream.ok()) << stream.status().message();
  EXPECT_EQ(data_test::ReadRaw(path), FromHex(kHeaderHex));
  ASSERT_TRUE(stream->Append(Frame(7)).ok());
  ASSERT_TRUE(stream->Close().ok());
  EXPECT_EQ(data_test::ReadRaw(path), StreamImage({7}));
  // The hand-built image reads back as the frame's values.
  data_test::WriteRaw(path, StreamImage({7, -1}));
  const Result<std::vector<DataFile>> frames = ReadAppendStream(path, kLimit);
  ASSERT_TRUE(frames.ok()) << frames.status().message();
  ASSERT_EQ(frames->size(), 2U);
  ExpectFrame((*frames)[0], 7);
  ExpectFrame((*frames)[1], -1);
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
    ExpectFrame((*frames)[i], static_cast<std::int64_t>(i));
  }
  EXPECT_EQ(data_test::ReadRaw(path), StreamImage({0, 1, 2, 3, 4}));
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
  EXPECT_EQ(
      CreateAppendStream(directory.path().native() + std::string("/a\0b", 4))
          .status()
          .code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(CreateAppendStream(directory.path() / "no" / "s").status().code(),
            ErrorCode::kIo);
  EXPECT_EQ(directory.Names(), std::vector<std::string>{"s"});
}

// A failed header write (stopped by the file-size limit) removes the file.
TEST(AppendStream, CreateRemovesTheFileWhenTheHeaderFails) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  {
    const data_test::FileSizeLimit limit(8);
    ASSERT_TRUE(limit.ok());
    const Result<AppendStream> created = CreateAppendStream(path);
    EXPECT_EQ(created.status().code(), ErrorCode::kIo);
    EXPECT_EQ(created.status().native_code(), EFBIG);
    EXPECT_EQ(created.status().message(),
              "append stream: the header cannot be written");
  }
  EXPECT_TRUE(directory.Names().empty());
}

// Two streams on one file: an append through the stream that did not see
// the other's frame is refused before it writes, so a failed append (which
// cuts the file back) cannot remove the other stream's frame.
TEST(AppendStream, AStaleStreamIsRefusedAndCutsNothing) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "s";
  Result<AppendStream> a = CreateAppendStream(path);
  ASSERT_TRUE(a.ok());
  Result<AppendStream> b = OpenAppendStream(path, kLimit);
  ASSERT_TRUE(b.ok());
  ASSERT_TRUE(a->Append(Frame(1)).ok());
  const std::vector<std::byte> before = data_test::ReadRaw(path);
  EXPECT_EQ(before, StreamImage({1}));
  {
    const data_test::FileSizeLimit limit(before.size() + 20);
    ASSERT_TRUE(limit.ok());
    const Status stale = b->Append(Frame(2));
    EXPECT_EQ(stale.code(), ErrorCode::kInvalidState);
    EXPECT_EQ(stale.message(),
              "append stream: the file changed since the last append");
  }
  EXPECT_EQ(data_test::ReadRaw(path), before);
  EXPECT_EQ(b->Append(Frame(2)).code(), ErrorCode::kInvalidState);
  EXPECT_EQ(data_test::ReadRaw(path), before);
  EXPECT_EQ(b->frames(), 0);
  ASSERT_TRUE(a->Append(Frame(3)).ok());
  ASSERT_TRUE(a->Close().ok());
  ASSERT_TRUE(b->Close().ok());
  EXPECT_EQ(data_test::ReadRaw(path), StreamImage({1, 3}));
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
  ASSERT_EQ(good, StreamImage({1, 2}));
  const std::size_t first_frame = 8 + FrameImage(1).size();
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
  const std::vector<std::byte> two = data_test::ReadRaw(path);
  EXPECT_EQ(two, StreamImage({1, 3}));
  EXPECT_EQ(reopened->Append(invalid).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(reopened->frames(), 2);
  EXPECT_EQ(data_test::ReadRaw(path), two);
  // The stream stays usable after the refusal.
  ASSERT_TRUE(reopened->Append(Frame(5)).ok());
  ASSERT_TRUE(reopened->Close().ok());
  EXPECT_EQ(data_test::ReadRaw(path), StreamImage({1, 3, 5}));
}

}  // namespace
}  // namespace imce
