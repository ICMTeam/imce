// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/sha256.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <new>
#include <span>
#include <string>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace internal_foundation_io_sha256 {
namespace {

// FIPS 180-4, section 4.2.2: the first 32 bits of the fractional parts of
// the cube roots of the first 64 primes.
constexpr std::array<std::uint32_t, 64> kRoundConstants = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
    0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
    0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
    0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
    0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
    0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
    0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
    0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
    0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

// FIPS 180-4, section 5.3.3: the first 32 bits of the fractional parts of
// the square roots of the first 8 primes.
constexpr std::array<std::uint32_t, 8> kInitialState = {
    0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
    0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};

constexpr std::size_t kBlockBytes = 64;

std::uint32_t LoadBigEndian(const std::byte* bytes) noexcept {
  std::uint32_t word = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    word = (word << 8U) | std::to_integer<std::uint32_t>(bytes[i]);
  }
  return word;
}

}  // namespace
}  // namespace internal_foundation_io_sha256

Sha256::Sha256() noexcept
    : state_(internal_foundation_io_sha256::kInitialState) {}

void Sha256::Compress(const std::byte* block) noexcept {
  using internal_foundation_io_sha256::kRoundConstants;
  using internal_foundation_io_sha256::LoadBigEndian;
  // FIPS 180-4, section 6.2.2.
  std::array<std::uint32_t, 64> w{};
  for (std::size_t t = 0; t < 16; ++t) {
    w[t] = LoadBigEndian(block + (4 * t));
  }
  for (std::size_t t = 16; t < 64; ++t) {
    const std::uint32_t s0 =
        std::rotr(w[t - 15], 7) ^ std::rotr(w[t - 15], 18) ^ (w[t - 15] >> 3U);
    const std::uint32_t s1 =
        std::rotr(w[t - 2], 17) ^ std::rotr(w[t - 2], 19) ^ (w[t - 2] >> 10U);
    w[t] = w[t - 16] + s0 + w[t - 7] + s1;
  }
  std::uint32_t a = state_[0];
  std::uint32_t b = state_[1];
  std::uint32_t c = state_[2];
  std::uint32_t d = state_[3];
  std::uint32_t e = state_[4];
  std::uint32_t f = state_[5];
  std::uint32_t g = state_[6];
  std::uint32_t h = state_[7];
  for (std::size_t t = 0; t < 64; ++t) {
    const std::uint32_t big_s1 =
        std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
    const std::uint32_t choose = (e & f) ^ (~e & g);
    const std::uint32_t t1 = h + big_s1 + choose + kRoundConstants[t] + w[t];
    const std::uint32_t big_s0 =
        std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
    const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
    const std::uint32_t t2 = big_s0 + majority;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  state_[0] += a;
  state_[1] += b;
  state_[2] += c;
  state_[3] += d;
  state_[4] += e;
  state_[5] += f;
  state_[6] += g;
  state_[7] += h;
}

void Sha256::Update(std::span<const std::byte> bytes) noexcept {
  using internal_foundation_io_sha256::kBlockBytes;
  length_ += static_cast<std::uint64_t>(bytes.size());
  std::size_t position = 0;
  if (buffered_ > 0) {
    const std::size_t take = std::min(kBlockBytes - buffered_, bytes.size());
    for (std::size_t i = 0; i < take; ++i) {
      buffer_[buffered_ + i] = bytes[i];
    }
    buffered_ += take;
    position = take;
    if (buffered_ < kBlockBytes) {
      return;
    }
    Compress(buffer_.data());
    buffered_ = 0;
  }
  while (bytes.size() - position >= kBlockBytes) {
    Compress(bytes.data() + position);
    position += kBlockBytes;
  }
  for (; position < bytes.size(); ++position) {
    buffer_[buffered_++] = bytes[position];
  }
}

void Sha256::Update(std::string_view text) noexcept {
  Update(std::as_bytes(std::span(text.data(), text.size())));
}

Sha256Digest Sha256::Finish() noexcept {
  using internal_foundation_io_sha256::kBlockBytes;
  // FIPS 180-4, section 5.1.1: a 1 bit, zeros to 448 bits modulo 512, and
  // the length in bits as a 64-bit big-endian integer.
  const std::uint64_t bits = length_ * 8U;
  buffer_[buffered_++] = std::byte{0x80};
  if (buffered_ > kBlockBytes - 8) {
    while (buffered_ < kBlockBytes) {
      buffer_[buffered_++] = std::byte{0};
    }
    Compress(buffer_.data());
    buffered_ = 0;
  }
  while (buffered_ < kBlockBytes - 8) {
    buffer_[buffered_++] = std::byte{0};
  }
  for (std::size_t i = 0; i < 8; ++i) {
    buffer_[kBlockBytes - 1 - i] =
        static_cast<std::byte>((bits >> (8U * i)) & 0xffU);
  }
  Compress(buffer_.data());
  Sha256Digest digest{};
  for (std::size_t word = 0; word < 8; ++word) {
    for (std::size_t i = 0; i < 4; ++i) {
      digest[(4 * word) + i] =
          static_cast<std::byte>((state_[word] >> (24U - (8U * i))) & 0xffU);
    }
  }
  *this = Sha256();
  return digest;
}

Sha256Digest ComputeSha256(std::span<const std::byte> bytes) noexcept {
  Sha256 sha;
  sha.Update(bytes);
  return sha.Finish();
}

Sha256Digest ComputeSha256(std::string_view text) noexcept {
  Sha256 sha;
  sha.Update(text);
  return sha.Finish();
}

Result<std::string> ToHex(const Sha256Digest& digest) noexcept {
  constexpr std::string_view kDigits = "0123456789abcdef";
  try {
    std::string text(2 * digest.size(), '0');
    for (std::size_t i = 0; i < digest.size(); ++i) {
      const auto value = std::to_integer<unsigned int>(digest[i]);
      text[2 * i] = kDigits[value >> 4U];
      text[(2 * i) + 1] = kDigits[value & 0xfU];
    }
    return text;
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "the text cannot be allocated");
  }
}

Result<FileProvenance> DescribeFile(
    const std::filesystem::path& path) noexcept {
  Result<File> file = OpenFileForRead(path);
  if (!file.ok()) {
    return file.status();
  }
  Sha256 sha;
  FileProvenance provenance;
  std::array<std::byte, 65536> chunk{};
  while (true) {
    Result<std::size_t> count = file->ReadSome(chunk);
    if (!count.ok()) {
      return count.status();
    }
    if (*count == 0) {
      break;
    }
    if (static_cast<std::uint64_t>(*count) >
        kMaxSha256Bytes - provenance.bytes) {
      return Status(ErrorCode::kOverflow,
                    "the file is longer than SHA-256 accepts");
    }
    sha.Update(std::span<const std::byte>(chunk).first(*count));
    provenance.bytes += static_cast<std::uint64_t>(*count);
  }
  if (Status closed = file->Close(); !closed.ok()) {
    return closed;
  }
  provenance.sha256 = sha.Finish();
  return provenance;
}

}  // namespace imce
