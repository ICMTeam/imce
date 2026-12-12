// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.core.no_exceptions: the
// public headers of foundation.core, through the layer's umbrella header,
// compile with exceptions disabled (CODING_STANDARD 3.8).
#include <cstdint>
#include <string>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Result<std::int32_t> Narrow(std::int64_t value) {
  Result<std::int64_t> sum = CheckedAdd<std::int64_t>(value, 1);
  if (!sum.ok()) {
    return sum.status();
  }
  Result<std::int64_t> product = CheckedMultiply<std::int64_t>(*sum, 2);
  if (!product.ok()) {
    return product.status();
  }
  IMCE_DEBUG_ASSERT(*product != 0);
  return CheckedCast<std::int32_t>(*product);
}

[[maybe_unused]] Result<std::string> Describe(const Status& status) {
  IMCE_ASSERT_MESSAGE(!status.ok(), "a failure is described");
  if (ErrorCodeName(status.code()).empty()) {
    return Status(ErrorCode::kInternal);
  }
  return ToString(status);
}

}  // namespace
}  // namespace imce
