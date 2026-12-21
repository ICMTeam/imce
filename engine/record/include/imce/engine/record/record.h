// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.record: persistence of the record of a relaxation ODE
 *   request, its replay, and the export of calibration rows.
 *
 * **Record.** MakeRunRecord() turns a request of RunOde() (engine.run), the
 * cards it was given and its result into a JSON document (foundation.io);
 * MakeRefusedRecord() does the same for a request that RunOde() refused as
 * invalid. WriteRunRecord() writes the canonical text of foundation.io,
 * which keeps every number exactly, and ReadRunRecord() reads it back into
 * an equal document. A record has the members
 *
 * - `format` (RunRecordFormat()), `version` (RunRecordVersion()), `id`
 *   (an identifier of the contracts: a letter or digit, then up to 127 of
 *   `A-Z a-z 0-9 . _ -`) and `provenance` (`engine_version`, `commit`: 40
 *   lower-case hexadecimal digits);
 * - `cards`: the ids of the cards given to RunOde(), in order;
 * - `request`: `mode`, `model` (`epsilon`, `initial_value`, `start`,
 *   `end`), `devices`, `targets` (`qoi`, `tolerance`), `sample_times` and
 *   `budget` (`wall_time_seconds`, `memory_bytes`), as given;
 * - `refusal`: the refusal (`code` `invalid-argument`, `message`), or
 *   null;
 * - `run`: null for a refusal, otherwise every member of OdeRunResult:
 *   `selection`, `attempts` (each also with `weighted_work`, its accepted
 *   solves weighted with the selection's weights), `retry`,
 *   `retry_predicted_time_ns`, `first_verdict`, `events`, `state`,
 *   `outcome`, `reason`, `evidence`, `qoi_verdicts` and `charges` (times
 *   in integer nanoseconds, work counts as integers, every double as a
 *   JSON number with its exact bits, enumerations by name);
 * - `run_record`: the run record of ADR 0005 (contract `run_record`,
 *   version kNewestContractVersion of foundation.records), valid against
 *   its schema, or null; `run_record_gap`: null, or, when `run_record` is
 *   null, why contract 0.1.0 cannot represent the request: a refusal or a
 *   request stopped before selection (0.1.0 requires a selection with a
 *   candidate), a request cancelled at `retry_scheduled`, after an attempt
 *   that ended (0.1.0 has `failed`/`cancelled` only with a cancelled
 *   attempt or none), or the first schema violation of the document
 *   built.
 *
 * The record keeps the run record of the contract, which ADR 0005 makes the
 * stored record of a request, and next to it what 0.1.0 does not hold and
 * the replay needs: the request as RunOde() received it, the time of every
 * event and the result of every solve and estimate. The run record is made
 * from the same request and result: the problem (`id` the record's id,
 * QoI `q<t>` for target t, `endpoint` or `samples` with the sample times
 * and `linear` interpolation, metric `max_abs`), the selection (weights of
 * the six counts, those engine.select does not weigh 0; candidate `c<i>`
 * for candidate i, its card as `method`, N as `steps`, device `cpu`,
 * admissible when not excluded, the exclusion as `reason`, its weighted
 * work as `predicted_work`), the attempts (status `cancelled` or
 * `stopped_by_budget` for a last attempt the request stopped inside, at
 * `attempt_started` or at `solved` with N steps, `failed` for a failed or
 * unfinished solve, else `completed`;
 * steps and work of kernels.time, `unknowns_times_steps` the steps of the
 * scalar model), the results of the last attempt's delivered solution, the
 * assessment (the outcome and its reason; a QoI assessment per target only
 * when RunOde() judged estimates, that is when the request completed and
 * its last attempt was estimated, with the estimator of that attempt's
 * candidate) and the cost: the work, the weighted work, the wall time, the
 * peak memory and the phases (seconds are nanoseconds / 1e9, as RunOde()
 * and Assess() compute them), each interval between
 * events charged as engine.run charges it and mapped to the contract's
 * phases: `selection` to `selection`; in the first attempt, the estimation
 * to `estimation`, the delivered solve to `trials` (an attempt is the
 * trial of the chosen candidate; rule-based selection runs none) and the
 * control to `initialisation`; every interval of the retry to `retries`;
 * the assessment to `assessment`.
 *
 * **Replay.** ReplayRunRecord() runs the recorded request again with
 * RunOde() and the same cards, on a clock that returns, at its k-th
 * reading, the `elapsed_ns` of the record's k-th event. engine.run reads
 * its clock exactly once per event and decides every budget question from
 * these readings, so the replay sees the times the recorded run saw. A
 * recorded cancellation (a `stopped` event with state `cancelled`) is
 * requested again by the replay's sink when it receives the event before
 * that `stopped`, the safe point at which the recorded run saw it. The
 * replay's record is then compared with the stored one, member by member
 * and bit by bit (Json::Equals()), in five groups:
 *
 * - **strategy**: `selection` (every candidate, its prediction and the
 *   choice), the `candidate`, `card` and `coarse_steps` of each attempt,
 *   `retry` and `retry_predicted_time_ns`;
 * - **steps**: `events` and `attempts` (every solve's work, estimate,
 *   status, endpoint, samples and time);
 * - **verdict**: `state`, `outcome`, `reason`, `first_verdict`,
 *   `evidence`, `qoi_verdicts`, and the refusal of a refused request;
 * - **cost**: `charges` without `peak_memory_bytes`;
 * - **contract**: `run_record` without `cost.measured.peak_memory_bytes`,
 *   and `run_record_gap`.
 *
 * The recorded event times are the replay's input: a stored time that
 * was changed is reproduced in the replayed events, and the change shows
 * where it has effects, in the time charged to the phases (cost) and in
 * the budget decisions it moves (steps, strategy, verdict).
 *
 * Peak memory is a measurement of the replaying process, not of the
 * request: it is kept in the record and not compared. Every decision that
 * depends on it (a memory budget between the recorded and the replayed
 * peak) can differ: the verdict, and through the retry decision the
 * strategy and the steps; the difference is then reported.
 *
 * **Calibration rows.** ExportCalibrationRows() writes CSV (RFC 4180, line
 * feed line ends): a header, then for each record, in order, one row per
 * attempt and target, or one row per target for a record without attempts
 * (a refused, infeasible or early cancelled or stopped request), or one
 * row if it also has no target. Every record gives rows, whatever its
 * outcome: failed, refused and rejected requests included. The columns
 * are
 *
 * `rows_version, record_version, record, attempt, card, coarse_steps,
 * target, qoi, tolerance, predicted_estimate, estimate, met,
 * predicted_weighted_work, weighted_work, attempt_time_ns, wall_time_ns,
 * state, outcome, reason, refusal`
 *
 * `rows_version` is CalibrationRowsVersion() in every row. An absent value
 * is an empty field: `attempt` (from 0), `card`, `coarse_steps`,
 * `predicted_estimate` (the predicted estimate of the target by the
 * attempt's candidate, absent when the candidate has none),
 * `estimate` (step doubling of the attempt; absent when unavailable or not
 * estimated), `met` (`true` or `false` from the verdict's judgement of the
 * target, only in the rows of the last attempt, absent when the evidence
 * does not judge it), `predicted_weighted_work` (the candidate's),
 * `weighted_work` (the attempt's) and `attempt_time_ns`. `state`,
 * `outcome` and `reason` are the request's; for a refused request
 * `refusal` is the error code (`invalid-argument`), `state` and `reason`
 * are `invalid_request` and `outcome` is `failed`. Doubles are written in
 * the shortest form that reads back as the same double.
 *
 * No function throws. A failed allocation is reported as
 * ErrorCode::kAllocation.
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_RECORD_RECORD_H_
#define IMCE_ENGINE_RECORD_RECORD_H_

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/run.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"

namespace imce {

/**
 * @brief The `format` of a record.
 * @return `imce.engine.record`.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view RunRecordFormat() noexcept;

/**
 * @brief The `version` of the records this build writes and reads.
 * @return `0.1.0`.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view RunRecordVersion() noexcept;

/**
 * @brief The version of the calibration rows, written in each row.
 * @return `0.1.0`.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view CalibrationRowsVersion() noexcept;

/**
 * @brief Where a record was made: the `provenance` of the record and of
 *   its run record.
 * @ingroup imce_engine
 */
struct RecordProvenance {
  /// The version of the engine; not empty.
  std::string engine_version;
  /// The commit: 40 lower-case hexadecimal digits.
  std::string commit;
};

/**
 * @brief The record of a request that RunOde() ran.
 * @param[in] id The record's id.
 * @param[in] provenance Where it was made.
 * @param[in] cards The cards given to RunOde().
 * @param[in] request The request given to RunOde().
 * @param[in] result Its result.
 * @return The record; kInvalidArgument if the record would not be valid
 *   (ReadRunRecord()): the id is not an identifier, the provenance is
 *   malformed, a double of the request or result is not finite, an
 *   enumeration holds a value outside it or a count is out of its range;
 *   kAllocation.
 * @note Thread-safe for distinct arguments; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<Json> MakeRunRecord(std::string_view id,
                                         const RecordProvenance& provenance,
                                         std::span<const MethodCard> cards,
                                         const OdeRunRequest& request,
                                         const OdeRunResult& result) noexcept;

/**
 * @brief The record of a request that RunOde() refused as invalid.
 * @param[in] id The record's id.
 * @param[in] provenance Where it was made.
 * @param[in] cards The cards given to RunOde().
 * @param[in] request The request given to RunOde().
 * @param[in] refusal The status RunOde() returned: ErrorCode::
 *   kInvalidArgument. Other failures (allocation, overflow, a clock that
 *   goes back) are failures of an execution, not of the request, and are
 *   not recorded.
 * @return The record; kInvalidArgument if the refusal's code is another,
 *   or for the reasons of MakeRunRecord(); kAllocation.
 * @note Thread-safe for distinct arguments; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<Json> MakeRefusedRecord(std::string_view id,
                                             const RecordProvenance& provenance,
                                             std::span<const MethodCard> cards,
                                             const OdeRunRequest& request,
                                             const Status& refusal) noexcept;

/**
 * @brief Writes a record as canonical JSON text (WriteJson()).
 * @param[in] record A record.
 * @return The text; the refusal of ReadRunRecord()'s checks for a document
 *   that is not a valid record; kAllocation.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<std::string> WriteRunRecord(const Json& record) noexcept;

/**
 * @brief Reads a record.
 *
 * A record is valid when it is an object whose `format` is
 * RunRecordFormat() and whose `version` is RunRecordVersion(), it is valid
 * against the schema of the record (every member above, exactly, with the
 * names of every enumeration and the range of every integer of its C++
 * type; time in nanoseconds and work counts of kernels.time not negative),
 * exactly one of `refusal` and `run` is null, exactly one of `run_record`
 * and `run_record_gap` is null, a `run_record` is a valid contract
 * document of contract `run_record` (foundation.records), `evidence` and
 * `qoi_verdicts` have one element per target, each attempt's `estimates`
 * one per target when an `estimated` event names the attempt and none
 * otherwise, each candidate's `predicted_estimates` none or one per
 * target, and every attempt's `candidate` names a candidate of the
 * selection. The schemas are checked on the text as written, with every
 * number exact (ReadRecordText() of foundation.records:
 * `1.00000000000000001` is not an integer), and again on the JSON value
 * read. An integer of the record schema or of the `run_record` contract
 * is accepted only when written as a JSON integer literal (no fraction, no
 * exponent; ParseJson() reads those in @f$[-2^{63}, 2^{64} - 1]@f$ and the
 * schema bounds each member further): a number such as `3.0`, `3e0` or
 * `9007199254740993.0` where the schema wants an integer is refused, the
 * message naming its pointer and `integer literal`.
 * @param[in] text JSON text.
 * @return The record; kEncoding for text that is not JSON (ParseJson()),
 *   or a document that is not a valid record (the message names the first
 *   violation); kVersion for a record of another `version`, or a
 *   `run_record` of a contract version this build does not implement;
 *   kAllocation.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<Json> ReadRunRecord(std::string_view text) noexcept;

/**
 * @brief The outcome of a replay.
 * @ingroup imce_engine
 */
struct ReplayReport {
  /// The strategy is bit-identical.
  bool strategy_identical = false;
  /// The steps are bit-identical.
  bool steps_identical = false;
  /// The verdict is bit-identical.
  bool verdict_identical = false;
  /// The cost (without peak memory) is bit-identical.
  bool cost_identical = false;
  /// The run record (without peak memory) and its gap are bit-identical.
  bool contract_identical = false;
  /// The members of `run` (and `refusal`, `run`, `run_record` or
  /// `run_record_gap`) that differ, in key order.
  std::vector<std::string> differences;
  /// The record of the replay, with the stored record's id and provenance.
  Json replayed;
  /// The result of the replay; none if RunOde() refused the request.
  std::optional<OdeRunResult> result;

  /**
   * @brief Whether the replay is bit-identical in every group.
   * @return True when strategy, steps, verdict, cost and the run record
   *   are identical.
   */
  [[nodiscard]] bool identical() const noexcept {
    return strategy_identical && steps_identical && verdict_identical &&
           cost_identical && contract_identical;
  }
};

/**
 * @brief Replays a record (see the file description).
 * @param[in] cards The cards; their ids must be the record's `cards`.
 * @param[in] record A record (ReadRunRecord()'s checks apply).
 * @return The report; the refusal of ReadRunRecord()'s checks;
 *   kInvalidArgument if the ids of `cards` differ from the record's;
 *   the failure of RunOde() when it is not a refusal of the request
 *   (ErrorCode::kInvalidArgument): an execution of the replay that failed
 *   is not a replay; kAllocation. A replay that differs is a report, not an
 *   error.
 * @note Not thread-safe for one record; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<ReplayReport> ReplayRunRecord(
    std::span<const MethodCard> cards, const Json& record) noexcept;

/**
 * @brief Writes the calibration rows of records (see the file
 *   description).
 * @param[in] records Records (ReadRunRecord()'s checks apply to each).
 * @return The CSV text, the header alone for no record; the refusal of a
 *   record by ReadRunRecord()'s checks; kAllocation.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<std::string> ExportCalibrationRows(
    std::span<const Json> records) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_RECORD_RECORD_H_
