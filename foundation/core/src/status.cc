// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:src/core/status.cc
#include "imce/foundation/core/status.h"

#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"

namespace imce {

std::string_view ErrorCodeName(ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::kOk:
      return "ok";
    case ErrorCode::kInvalidArgument:
      return "invalid-argument";
    case ErrorCode::kShape:
      return "shape";
    case ErrorCode::kIndex:
      return "index";
    case ErrorCode::kOverflow:
      return "overflow";
    case ErrorCode::kInvalidState:
      return "invalid-state";
    case ErrorCode::kAllocation:
      return "allocation";
    case ErrorCode::kMemoryAccess:
      return "memory-access";
    case ErrorCode::kMemoryTransfer:
      return "memory-transfer";
    case ErrorCode::kUnsupported:
      return "unsupported";
    case ErrorCode::kUnavailable:
      return "unavailable";
    case ErrorCode::kProvider:
      return "provider";
    case ErrorCode::kNumerical:
      return "numerical";
    case ErrorCode::kConfiguration:
      return "configuration";
    case ErrorCode::kIo:
      return "io";
    case ErrorCode::kEndOfFile:
      return "end-of-file";
    case ErrorCode::kEncoding:
      return "encoding";
    case ErrorCode::kVersion:
      return "version";
    case ErrorCode::kInternal:
      return "internal";
  }
  return "unknown";
}

Status::Status(ErrorCode code, std::string_view message,
               std::string_view provider, std::int64_t native_code) noexcept
    : code_(code), native_code_(native_code) {
  IMCE_ASSERT_MESSAGE(
      code_ != ErrorCode::kOk ||
          (message.empty() && provider.empty() && native_code_ == 0),
      "an OK Status cannot carry failure diagnostics");
  if (message.empty() && provider.empty()) {
    return;
  }
  try {
    diagnostics_ = std::make_shared<const Diagnostics>(
        Diagnostics{std::string(message), std::string(provider)});
  } catch (const std::exception&) {
    // std::bad_alloc or std::length_error: the diagnostics are dropped; the
    // code and native code are kept.
    diagnostics_.reset();
  }
}

Status Status::Ok() noexcept { return {}; }

Result<std::string> ToString(const Status& status) noexcept {
  try {
    if (status.ok()) {
      return {std::string("ok")};
    }
    std::string output(ErrorCodeName(status.code()));
    if (!status.provider().empty()) {
      output.append(" [");
      output.append(status.provider());
      if (status.native_code() != 0) {
        output.push_back(':');
        output.append(std::to_string(status.native_code()));
      }
      output.push_back(']');
    } else if (status.native_code() != 0) {
      output.append(" [native:");
      output.append(std::to_string(status.native_code()));
      output.push_back(']');
    }
    if (!status.message().empty()) {
      output.append(": ");
      output.append(status.message());
    }
    return {std::move(output)};
  } catch (const std::exception&) {
    // std::bad_alloc, or std::length_error for a text longer than a
    // std::string can hold: either way the string cannot be made.
    return Status(ErrorCode::kAllocation);
  }
}

}  // namespace imce
