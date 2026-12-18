// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.request: semantic validation and normalisation of a
 *   request, a problem specification document of the contracts of ADR 0005.
 *
 * ReadProblemRequest() reads the text and NormaliseProblemRequest() takes a
 * document. A request is accepted only when it is valid against its schema
 * (foundation.records, ValidateContractDocument()) and meets the semantic
 * rules the schema cannot express (ADR 0005, "semantic validation"). Each
 * rule broken is reported as a field-level reason: a RecordViolation whose
 * `pointer` is the JSON Pointer of the offending field, whose `keyword`
 * names the rule, and whose `message` explains it. Validation is staged:
 * a document that breaks its schema is refused with every schema
 * violation; a schema-valid document is refused with every semantic
 * violation (the semantic rules need the structure the schema ensures).
 *
 * The semantic rules. Values are compared exactly, by the mathematical
 * value of the numbers as written (ADR 0005: a reader decides from the
 * number's text where a double would change the decision); a request is
 * also refused when the doubles the engine computes with are unusable:
 *
 * - `representable` at the number: its nearest double is finite and, for
 *   a number other than zero, not zero; at `/budget/memory_bytes`: the
 *   integer is at most @f$2^{64}-1@f$;
 * - `interval_order` at `/model/interval/end`: `start < end`;
 * - `representable` at `/model/interval`: for an interval with
 *   `start < end`, the difference of the doubles of `end` and `start` is
 *   finite and positive;
 * - `unique` at `/qois/<k>/id`: no earlier QoI has the same id;
 * - `within_interval` at `/qois/<k>/times/<j>`:
 *   `start <= time <= end`;
 * - `unique` at `/declared_scales/<k>/name`: no earlier declared scale has
 *   the same name;
 * - `known_scale` at `/declared_scales/<k>/name`: the model has a scale of
 *   that name, `epsilon` for the relaxation model;
 * - `agrees_with_model` at `/declared_scales/<k>/value`: a declared
 *   `epsilon` equals `/model/epsilon`.
 *
 * The rules that relate fields (`interval_order`, `within_interval`,
 * `agrees_with_model` and the interval length) are checked only when the
 * fields they relate are representable, and `within_interval` only when
 * the interval is ordered with a finite positive length. A declared scale
 * with a
 * repeated name is reported as `unique` only.
 *
 * Normalisation: the scales the user declares, and only those (the engine
 * does not discover scales), sorted by name; the devices of the budget
 * without repetition in the order cpu, cuda; the observation times of each
 * QoI in the order given. The metric (`max_abs`) and the interpolation
 * (`linear`) are fixed by contract 0.1.0 and not stored.
 *
 * The request structures are values: copying one copies every field
 * (CODING_STANDARD 3.9).
 *
 * No function throws. A failed allocation is reported as
 * ErrorCode::kAllocation.
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_REQUEST_REQUEST_H_
#define IMCE_ENGINE_REQUEST_REQUEST_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"

namespace imce {

/**
 * @brief The mode of a request.
 * @ingroup imce_engine
 */
enum class ProblemMode : std::uint8_t {
  kNormal,     ///< `normal`: a user request; no reference is admitted (R9).
  kBenchmark,  ///< `benchmark`: a benchmark driver run.
};

/**
 * @brief The observation operator of a quantity of interest.
 * @ingroup imce_engine
 */
enum class ObservationKind : std::uint8_t {
  kEndpoint,  ///< `endpoint`: u at the end of the interval.
  kSamples,   ///< `samples`: u at the given times, linearly interpolated.
};

/**
 * @brief A device a budget allows.
 * @ingroup imce_engine
 */
enum class BudgetDevice : std::uint8_t {
  kCpu,   ///< `cpu`.
  kCuda,  ///< `cuda`.
};

/**
 * @brief The contract name of a device, for example `cpu`.
 * @param[in] device A device.
 * @return The name; empty for a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view BudgetDeviceName(BudgetDevice device) noexcept;

/**
 * @brief The relaxation model of contract 0.1.0:
 *   @f$u' = -(u - \cos t)/\varepsilon - \sin t@f$ on [start, end] with
 *   @f$u(\mathrm{start})@f$ = initial_value.
 * @ingroup imce_engine
 */
struct RequestModel {
  /// @f$\varepsilon@f$: finite and positive.
  double epsilon = 1.0;
  /// The initial value: finite.
  double initial_value = 0.0;
  /// The start of the interval: finite.
  double start = 0.0;
  /// The end of the interval: finite, greater than start, with a finite
  /// length.
  double end = 1.0;
};

/**
 * @brief A scale the user declares.
 * @ingroup imce_engine
 */
struct RequestScale {
  /// The name: a scale of the model.
  std::string name;
  /// The value: finite and positive, equal to the model's value.
  double value = 0.0;
};

/**
 * @brief A quantity of interest and its target.
 * @ingroup imce_engine
 */
struct RequestQoi {
  /// The id, unique in the request.
  std::string id;
  /// The observation operator.
  ObservationKind observation = ObservationKind::kEndpoint;
  /// The observation times, each in the interval, in the order given;
  /// empty for an endpoint QoI.
  std::vector<double> times;
  /// The target: the tolerance on the maximum absolute error of the
  /// observation, finite and positive.
  double tolerance = 0.0;
};

/**
 * @brief The compute budget.
 * @ingroup imce_engine
 */
struct RequestBudget {
  /// The wall time in seconds: finite and positive.
  double wall_time_seconds = 0.0;
  /// The memory in bytes: at least 1.
  std::uint64_t memory_bytes = 0;
  /// The devices allowed: at least one, without repetition, in the order
  /// of BudgetDevice.
  std::vector<BudgetDevice> devices;
};

/**
 * @brief A validated, normalised request.
 * @ingroup imce_engine
 */
struct ProblemRequest {
  /// The contract version of the document.
  std::string version;
  /// The id of the request.
  std::string id;
  /// The mode.
  ProblemMode mode = ProblemMode::kNormal;
  /// The model.
  RequestModel model;
  /// The declared scales, sorted by name; empty when none is declared.
  std::vector<RequestScale> scales;
  /// The quantities of interest, in the order given; at least one.
  std::vector<RequestQoi> qois;
  /// The budget.
  RequestBudget budget;
};

/**
 * @brief Validates a problem specification document and normalises it.
 * @param[in] document The document.
 * @param[out] violations If not null, set to every field-level reason the
 *   request is refused for (empty when it is accepted).
 * @return The request; kVersion if the document names a contract version
 *   this build does not implement; kInvalidArgument if it is not a problem
 *   specification, breaks its schema or breaks a semantic rule (see the
 *   file description), with the first violation as the message; or
 *   kAllocation.
 * @note Thread-safe for distinct outputs; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<ProblemRequest> NormaliseProblemRequest(
    const RecordValue& document,
    std::vector<RecordViolation>* violations = nullptr) noexcept;

/**
 * @brief Reads a request from its text and validates and normalises it.
 * @param[in] text The text, UTF-8.
 * @param[out] violations If not null, set to every field-level reason the
 *   request is refused for (empty when it is accepted). Unreadable text
 *   gives one violation with the empty pointer and the keyword `readable`.
 * @return The request; kEncoding for text ReadRecordText() refuses; or the
 *   failures of NormaliseProblemRequest().
 * @note Thread-safe for distinct outputs; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<ProblemRequest> ReadProblemRequest(
    std::string_view text,
    std::vector<RecordViolation>* violations = nullptr) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_REQUEST_REQUEST_H_
