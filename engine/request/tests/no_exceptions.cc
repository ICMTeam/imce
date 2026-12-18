// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.request.no_exceptions: the
// public header of engine.request, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include <vector>

#include "imce/engine.h"
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  std::vector<RecordViolation> violations;
  const Result<ProblemRequest> read = ReadProblemRequest("{}", &violations);
  if (read.ok()) {
    return Status(ErrorCode::kInternal, "an empty object is not a request");
  }
  const RecordValue document;
  const Result<ProblemRequest> normalised =
      NormaliseProblemRequest(document, &violations);
  if (normalised.ok() || BudgetDeviceName(BudgetDevice::kCpu).empty()) {
    return Status(ErrorCode::kInternal, "null is not a request");
  }
  return {};
}

}  // namespace
}  // namespace imce
