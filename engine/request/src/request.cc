// SPDX-License-Identifier: Apache-2.0
// engine.request: semantic validation and normalisation of a problem
// specification (see imce/engine/request/request.h).
#include "imce/engine/request/request.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/records/contracts.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"

namespace imce {
namespace internal_engine_request {
namespace {

std::string Describe(const RecordViolation& violation) {
  return (violation.pointer.empty() ? std::string("/") : violation.pointer) +
         ": " + violation.keyword + ": " + violation.message;
}

// Reads the fields of a schema-valid problem specification and collects the
// semantic violations. A field the schema guarantees but that is missing or
// of another kind marks the reader broken: a defect of the build.
class Reader {
 public:
  explicit Reader(std::vector<RecordViolation>& found) : found_(found) {}

  [[nodiscard]] bool broken() const { return broken_; }

  void Add(std::string pointer, std::string_view keyword,
           std::string_view message) {
    found_.emplace_back(std::move(pointer), std::string(keyword),
                        std::string(message));
  }

  const RecordValue& Child(const RecordValue& object, std::string_view key) {
    const Result<const RecordValue*> found = object.Find(key);
    if (!found.ok()) {
      broken_ = true;
      return null_;
    }
    return **found;
  }

  const RecordValue& Element(const RecordValue& array, std::size_t index) {
    const Result<const RecordValue*> found = array.At(index);
    if (!found.ok()) {
      broken_ = true;
      return null_;
    }
    return **found;
  }

  std::string Text(const RecordValue& value) {
    const Result<std::string_view> text = value.AsString();
    if (!text.ok()) {
      broken_ = true;
      return {};
    }
    return std::string(*text);
  }

  // The nearest double of a number, or nothing (with a `representable`
  // violation) when it is infinite or a non-zero number rounds to zero.
  std::optional<double> Real(const RecordValue& value,
                             const std::string& pointer) {
    const Result<double> number = value.AsDouble();
    if (number.ok()) {
      return *number;
    }
    if (number.status().code() == ErrorCode::kOverflow) {
      Add(pointer, "representable",
          "the number is not a finite double other than zero");
    } else {
      broken_ = true;
    }
    return std::nullopt;
  }

 private:
  std::vector<RecordViolation>& found_;
  bool broken_ = false;
  RecordValue null_;
};

std::string At(std::string_view prefix, std::size_t index) {
  return std::string(prefix) + "/" + std::to_string(index);
}

RequestModel ReadModel(Reader& reader, const RecordValue& document,
                       bool& interval_ok, std::optional<double>& epsilon) {
  RequestModel model;
  const RecordValue& json = reader.Child(document, "model");
  epsilon = reader.Real(reader.Child(json, "epsilon"), "/model/epsilon");
  const std::optional<double> initial =
      reader.Real(reader.Child(json, "initial_value"), "/model/initial_value");
  const RecordValue& interval = reader.Child(json, "interval");
  const std::optional<double> start =
      reader.Real(reader.Child(interval, "start"), "/model/interval/start");
  const std::optional<double> end =
      reader.Real(reader.Child(interval, "end"), "/model/interval/end");
  model.epsilon = epsilon.value_or(0.0);
  model.initial_value = initial.value_or(0.0);
  model.start = start.value_or(0.0);
  model.end = end.value_or(0.0);
  interval_ok = false;
  if (start && end) {
    if (!(*start < *end)) {
      reader.Add("/model/interval/end", "interval_order",
                 "the end of the interval is not after its start");
    } else if (!std::isfinite(*end - *start)) {
      reader.Add("/model/interval", "representable",
                 "the length of the interval is not a finite double");
    } else {
      interval_ok = true;
    }
  }
  return model;
}

std::vector<RequestScale> ReadScales(Reader& reader,
                                     const RecordValue& document,
                                     const std::optional<double>& epsilon) {
  std::vector<RequestScale> scales;
  const Result<const RecordValue*> declared = document.Find("declared_scales");
  if (!declared.ok()) {
    return scales;  // None declared: none is added.
  }
  std::vector<std::string> seen;
  for (std::size_t k = 0; k < (*declared)->size(); ++k) {
    const std::string pointer = At("/declared_scales", k);
    const RecordValue& json = reader.Element(**declared, k);
    RequestScale scale;
    scale.name = reader.Text(reader.Child(json, "name"));
    const std::optional<double> value =
        reader.Real(reader.Child(json, "value"), pointer + "/value");
    scale.value = value.value_or(0.0);
    if (std::find(seen.begin(), seen.end(), scale.name) != seen.end()) {
      reader.Add(pointer + "/name", "unique",
                 "an earlier declared scale has the same name");
      continue;
    }
    seen.push_back(scale.name);
    if (scale.name != "epsilon") {
      reader.Add(pointer + "/name", "known_scale",
                 "the relaxation model has no scale of this name; its scale "
                 "is epsilon");
      continue;
    }
    if (value && epsilon && *value != *epsilon) {
      reader.Add(pointer + "/value", "agrees_with_model",
                 "the declared epsilon differs from /model/epsilon");
      continue;
    }
    scales.push_back(std::move(scale));
  }
  std::stable_sort(scales.begin(), scales.end(),
                   [](const RequestScale& a, const RequestScale& b) {
                     return a.name < b.name;
                   });
  return scales;
}

std::vector<RequestQoi> ReadQois(Reader& reader, const RecordValue& document,
                                 const RequestModel& model, bool interval_ok) {
  std::vector<RequestQoi> qois;
  const RecordValue& list = reader.Child(document, "qois");
  for (std::size_t k = 0; k < list.size(); ++k) {
    const std::string pointer = At("/qois", k);
    const RecordValue& json = reader.Element(list, k);
    RequestQoi qoi;
    qoi.id = reader.Text(reader.Child(json, "id"));
    for (const RequestQoi& earlier : qois) {
      if (earlier.id == qoi.id) {
        reader.Add(pointer + "/id", "unique",
                   "an earlier quantity of interest has the same id");
        break;
      }
    }
    qoi.observation =
        reader.Text(reader.Child(json, "observation")) == "samples"
            ? ObservationKind::kSamples
            : ObservationKind::kEndpoint;
    qoi.tolerance =
        reader.Real(reader.Child(json, "tolerance"), pointer + "/tolerance")
            .value_or(0.0);
    if (qoi.observation == ObservationKind::kSamples) {
      const RecordValue& times = reader.Child(json, "times");
      qoi.times.reserve(times.size());
      for (std::size_t j = 0; j < times.size(); ++j) {
        const std::string at = At(pointer + "/times", j);
        const std::optional<double> time =
            reader.Real(reader.Element(times, j), at);
        if (time && interval_ok && (*time < model.start || *time > model.end)) {
          reader.Add(at, "within_interval",
                     "the observation time is outside the interval");
        }
        qoi.times.push_back(time.value_or(0.0));
      }
    }
    qois.push_back(std::move(qoi));
  }
  return qois;
}

RequestBudget ReadBudget(Reader& reader, const RecordValue& document) {
  RequestBudget budget;
  const RecordValue& json = reader.Child(document, "budget");
  budget.wall_time_seconds = reader
                                 .Real(reader.Child(json, "wall_time_seconds"),
                                       "/budget/wall_time_seconds")
                                 .value_or(0.0);
  const Result<std::uint64_t> memory =
      reader.Child(json, "memory_bytes").AsUint64();
  if (memory.ok()) {
    budget.memory_bytes = *memory;
  } else if (memory.status().code() == ErrorCode::kOverflow) {
    reader.Add("/budget/memory_bytes", "representable",
               "the memory size is above 2^64 - 1 bytes");
  } else if (!reader.broken()) {
    // The schema admits only integers of at least 1 here.
    reader.Add("/budget/memory_bytes", "representable",
               "the memory size is not an unsigned integer");
  }
  const RecordValue& devices = reader.Child(json, "devices");
  bool cpu = false;
  bool cuda = false;
  for (std::size_t k = 0; k < devices.size(); ++k) {
    const std::string name = reader.Text(reader.Element(devices, k));
    cpu = cpu || name == "cpu";
    cuda = cuda || name == "cuda";
  }
  if (cpu) {
    budget.devices.push_back(BudgetDevice::kCpu);
  }
  if (cuda) {
    budget.devices.push_back(BudgetDevice::kCuda);
  }
  return budget;
}

Result<ProblemRequest> Normalise(const RecordValue& document,
                                 std::vector<RecordViolation>& found) {
  const Result<const SchemaRegistry*> registry = ContractSchemas();
  if (!registry.ok()) {
    return registry.status();
  }
  Result<std::vector<RecordViolation>> schema =
      (*registry)->ValidateDocument(document);
  if (!schema.ok()) {
    return schema.status();
  }
  if (!schema->empty()) {
    found = std::move(*schema);
    const RecordViolation& first = found.front();
    const ErrorCode code =
        first.keyword == "version" && first.pointer == "/version"
            ? ErrorCode::kVersion
            : ErrorCode::kInvalidArgument;
    return Status(code, Describe(first));
  }
  Reader reader(found);
  const std::string contract = reader.Text(reader.Child(document, "contract"));
  if (!reader.broken() &&
      contract != ContractName(ContractKind::kProblemSpecification)) {
    reader.Add(
        "/contract", "const",
        "the document is a " + contract + ", not a problem specification");
    return Status(ErrorCode::kInvalidArgument, Describe(found.front()));
  }
  ProblemRequest request;
  request.version = reader.Text(reader.Child(document, "version"));
  request.id = reader.Text(reader.Child(document, "id"));
  request.mode = reader.Text(reader.Child(document, "mode")) == "benchmark"
                     ? ProblemMode::kBenchmark
                     : ProblemMode::kNormal;
  bool interval_ok = false;
  std::optional<double> epsilon;
  request.model = ReadModel(reader, document, interval_ok, epsilon);
  request.scales = ReadScales(reader, document, epsilon);
  request.qois = ReadQois(reader, document, request.model, interval_ok);
  request.budget = ReadBudget(reader, document);
  if (reader.broken()) {
    found.clear();
    return Status(ErrorCode::kInternal,
                  "a schema-valid problem specification lacks a field its "
                  "schema requires");
  }
  if (!found.empty()) {
    return Status(ErrorCode::kInvalidArgument, Describe(found.front()));
  }
  return request;
}

}  // namespace
}  // namespace internal_engine_request

std::string_view BudgetDeviceName(BudgetDevice device) noexcept {
  switch (device) {
    case BudgetDevice::kCpu:
      return "cpu";
    case BudgetDevice::kCuda:
      return "cuda";
  }
  return "";
}

Result<ProblemRequest> NormaliseProblemRequest(
    const RecordValue& document,
    std::vector<RecordViolation>* violations) noexcept {
  try {
    std::vector<RecordViolation> found;
    Result<ProblemRequest> request =
        internal_engine_request::Normalise(document, found);
    if (violations != nullptr) {
      *violations = std::move(found);
    }
    return request;
  } catch (const std::bad_alloc&) {
    if (violations != nullptr) {
      violations->clear();
    }
    return Status(ErrorCode::kAllocation, "engine.request: out of memory");
  }
}

Result<ProblemRequest> ReadProblemRequest(
    std::string_view text, std::vector<RecordViolation>* violations) noexcept {
  if (violations != nullptr) {
    violations->clear();
  }
  const Result<RecordValue> document = ReadRecordText(text);
  if (!document.ok()) {
    if (document.status().code() == ErrorCode::kAllocation) {
      return document.status();
    }
    try {
      if (violations != nullptr) {
        violations->emplace_back(std::string(), std::string("readable"),
                                 std::string(document.status().message()));
      }
      return Status(ErrorCode::kEncoding,
                    "/: readable: " + std::string(document.status().message()));
    } catch (const std::bad_alloc&) {
      if (violations != nullptr) {
        violations->clear();
      }
      return Status(ErrorCode::kAllocation, "engine.request: out of memory");
    }
  }
  return NormaliseProblemRequest(*document, violations);
}

}  // namespace imce
