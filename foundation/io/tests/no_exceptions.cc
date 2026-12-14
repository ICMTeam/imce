// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.io.no_exceptions: the
// public headers of foundation.io, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8).
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(ByteSource& source, ByteSink& sink) {
  std::array<std::byte, 8> bytes{};
  if (!ReadExact(source, std::span<std::byte>(bytes)).ok() ||
      !WriteAll(sink, std::span<const std::byte>(bytes)).ok() ||
      !EncodeLittleEndian(std::uint64_t{1}, std::span<std::byte>(bytes)).ok() ||
      !DecodeLittleEndian<double>(std::span<const std::byte>(bytes)).ok()) {
    return Status(ErrorCode::kInternal, "bytes");
  }
  Result<File> file = OpenFileForRead("x");
  if (!file.ok() || !file->Close().ok() || !ReadTextFile("x", 1).ok() ||
      !WriteTextFile("x", "").ok()) {
    return Status(ErrorCode::kInternal, "file");
  }
  Sha256 hash;
  hash.Update(std::string_view("abc"));
  if (!ToHex(hash.Finish()).ok() || !DescribeFile("x").ok()) {
    return Status(ErrorCode::kInternal, "sha256");
  }
  Result<Json> json = ParseJson("[]");
  if (!json.ok() || !json->Append(Json::Integer(1)).ok() ||
      !WriteJson(*json).ok() || !WriteJsonFile("x", *json).ok() ||
      !ReadJsonFile("x", 1).ok()) {
    return Status(ErrorCode::kInternal, "json");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
