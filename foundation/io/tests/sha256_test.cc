// SPDX-License-Identifier: Apache-2.0
// SHA-256 (FIPS 180-4) against the standard test vectors, the padding
// boundaries, split updates and file provenance.
#include "imce/foundation/io/sha256.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace {

std::string Hex(const Sha256Digest& digest) {
  const Result<std::string> hex = ToHex(digest);
  EXPECT_TRUE(hex.ok());
  return hex.ok() ? *hex : std::string();
}

// The message of `length` bytes (7 i + 3) mod 256, i = 0, 1, ...
std::vector<std::byte> Pattern(std::size_t length) {
  std::vector<std::byte> bytes(length);
  for (std::size_t i = 0; i < length; ++i) {
    bytes[i] = static_cast<std::byte>(((i * 7U) + 3U) % 256U);
  }
  return bytes;
}

// FIPS 180-4 examples (NIST CSRC "SHA256.pdf", "SHA2_Additional.pdf").
TEST(Sha256, StandardVectors) {
  EXPECT_EQ(Hex(ComputeSha256(std::string_view())),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  EXPECT_EQ(Hex(ComputeSha256("abc")),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  EXPECT_EQ(Hex(ComputeSha256(
                "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  EXPECT_EQ(
      Hex(ComputeSha256("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijkl"
                        "mnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopq"
                        "rstu")),
      "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
}

TEST(Sha256, OneMillionA) {
  const std::string text(1000000, 'a');
  EXPECT_EQ(Hex(ComputeSha256(text)),
            "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

// Lengths around the 55/56-byte padding boundary of one and two blocks;
// the expected digests are Python's hashlib.sha256 of the same bytes.
TEST(Sha256, PaddingBoundaries) {
  struct Case {
    std::size_t length;
    std::string_view digest;
  };
  const Case cases[] = {
      {1, "084fed08b978af4d7d196a7446a86b58009e636b611db16211b65a9aadff29c5"},
      {55, "e7313d333c272e639f790978283f9eb392e843d0f29b7016828bb1daa4aac70b"},
      {56, "4324d65f3c103567f5589c710bc08f8523f929a9272e3af36fc968e52abc6c27"},
      {57, "35df609437dcfea3279283ab79fd554e2bf78f8f7ae2de532d8ee300b09e8f73"},
      {63, "81c80242132f230c3bd41b3e63bbcff16107339549214a99614ff26664625055"},
      {64, "39e3d7b6b5d075d37d053ad89b24b41bef4f3c29760c84447cab3f3be1882241"},
      {65, "aacca6ff74fdbb296d165a45cecfa04e5127bc008770fbbdd48006f2d2fae95e"},
      {119, "9ce7368e4daf32341631b492e80359dc9f594b48453cd0dd5bf0b19279cc177e"},
      {120, "7836b787757e95e58b3ca5aec90b1b004e8deba1e50e9675af9cabf1a13a04b5"},
      {127, "a8d23e75d936f303d248888d9b165ee543f4cbafcad3c9dd2a79bd84faa11d07"},
      {128, "d2742f1f4ac6bb7ca2b239ee18402ba8b3f9f8e652d2a72973c2b9ba11c08cf6"},
      {129, "307f8fc2c1622b92762e818d39a185d4d667ad49a4b07ceae1f4afa008a93ec4"},
  };
  for (const Case& c : cases) {
    const std::vector<std::byte> bytes = Pattern(c.length);
    EXPECT_EQ(Hex(ComputeSha256(std::span<const std::byte>(bytes))), c.digest)
        << c.length;
  }
}

// Every split of a 300-byte message (more than four blocks) into three
// consecutive updates, empty parts included, gives the digest computed by
// Python's hashlib for the whole message.
TEST(Sha256, EverySplitIntoThreeUpdates) {
  constexpr std::string_view kDigest =
      "04773f8726c81cafcfa1a09a82664b98b00d2021031a1715bca1154f2dad3472";
  const std::vector<std::byte> bytes = Pattern(300);
  const std::span<const std::byte> all(bytes);
  for (std::size_t first = 0; first <= bytes.size(); ++first) {
    for (std::size_t second = first; second <= bytes.size(); ++second) {
      Sha256 hash;
      hash.Update(all.subspan(0, first));
      hash.Update(all.subspan(first, second - first));
      hash.Update(all.subspan(second));
      ASSERT_EQ(Hex(hash.Finish()), kDigest) << first << ' ' << second;
    }
  }
}

TEST(Sha256, FinishResets) {
  constexpr std::string_view kAbc =
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
  constexpr std::string_view kEmpty =
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
  Sha256 hash;
  hash.Update(std::string_view("abc"));
  EXPECT_EQ(Hex(hash.Finish()), kAbc);
  EXPECT_EQ(Hex(hash.Finish()), kEmpty);
  hash.Update(std::string_view("ab"));
  hash.Update(std::string_view("c"));
  EXPECT_EQ(Hex(hash.Finish()), kAbc);
}

TEST(Sha256, HexIsLowerCaseAndComplete) {
  Sha256Digest digest{};
  for (std::size_t i = 0; i < digest.size(); ++i) {
    digest[i] = static_cast<std::byte>((i * 8U) + 7U);
  }
  EXPECT_EQ(Hex(digest),
            "070f171f272f373f474f575f676f777f878f979fa7afb7bfc7cfd7dfe7eff7ff");
}

TEST(DescribeFile, SizeAndDigestAcrossChunks) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() /
      ("imce foundation io " + std::to_string(::getpid()) + " digest.bin");
  // 64 KiB chunks: one more than two chunks.
  const std::vector<std::byte> bytes = Pattern((2U * 65536U) + 1U);
  {
    Result<File> file = OpenFileForWrite(path);
    ASSERT_TRUE(file.ok());
    ASSERT_TRUE(WriteAll(*file, std::span<const std::byte>(bytes)).ok());
    ASSERT_TRUE(file->Close().ok());
  }
  const Result<FileProvenance> described = DescribeFile(path);
  ASSERT_TRUE(described.ok());
  EXPECT_EQ(described->bytes, bytes.size());
  EXPECT_EQ(Hex(described->sha256),
            "21f757fbb73d921451294c3339cf6f5a50e6b3b64e42b0d85683a8a77cafd9bf");
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
  EXPECT_EQ(DescribeFile(path).status().code(), ErrorCode::kIo);
  EXPECT_EQ(DescribeFile(std::string("a\0b", 3)).status().code(),
            ErrorCode::kInvalidArgument);
}

}  // namespace
}  // namespace imce
