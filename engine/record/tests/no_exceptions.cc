// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.record.no_exceptions: the
// public header of engine.record, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include <span>
#include <string>
#include <string_view>

#include "imce/engine.h"
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  const std::string_view devices[] = {"cpu"};
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1e-3}};
  OdeRunRequest request;
  request.model.epsilon = 1.0;
  request.devices = devices;
  request.targets = targets;
  request.budget.wall_time_seconds = 1.0;
  request.budget.memory_bytes = 1;
  const RecordProvenance provenance{"v",
                                    "0123456789abcdef0123456789abcdef01234567"};
  const Result<Json> refused =
      MakeRefusedRecord("r", provenance, std::span<const MethodCard>(), request,
                        Status(ErrorCode::kInvalidArgument, "x"));
  const Result<Json> made = MakeRunRecord(
      "r", provenance, std::span<const MethodCard>(), request, OdeRunResult{});
  if (!refused.ok() || !made.ok()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  const Result<std::string> text = WriteRunRecord(*refused);
  const Result<Json> read = ReadRunRecord(text.ok() ? *text : "");
  const Result<ReplayReport> replay =
      ReplayRunRecord(std::span<const MethodCard>(), *refused);
  const Result<std::string> rows =
      ExportCalibrationRows(std::span<const Json>(&*refused, 1));
  if (!read.ok() || !replay.ok() || !replay->identical() || !rows.ok() ||
      RunRecordFormat().empty() || RunRecordVersion().empty() ||
      CalibrationRowsVersion().empty()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return {};
}

}  // namespace
}  // namespace imce
