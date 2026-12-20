// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.record: persistence of the record of a relaxation ODE
 *   request, its replay, and the export of calibration rows.
 *
 * **Record.** MakeRunRecord() turns a request of RunOde() (engine.run), the
 * ids of the cards it was given and its result into a JSON document
 * (foundation.io); MakeRefusedRecord() does the same for a request that
 * RunOde() refused. WriteRunRecord() writes the canonical text of
 * foundation.io, which keeps every number exactly, and ReadRunRecord() reads
 * it back into an equal document. A record has the members
 *
 * - `format` (RunRecordFormat()), `version` (RunRecordVersion()) and `id`
 *   (1 to 128 characters of `A-Z a-z 0-9 . _ -`);
 * - `cards`: the ids of the cards given to RunOde(), in order;
 * - `request`: `mode`, `model` (`epsilon`, `initial_value`, `start`,
 *   `end`), `devices`, `targets` (`qoi`, `tolerance`), `sample_times` and
 *   `budget` (`wall_time_seconds`, `memory_bytes`), as given;
 * - `refusal`: the refusal's `code` (ErrorCodeName()) and `message`, or
 *   null;
 * - `run`: null for a refusal, otherwise every member of OdeRunResult:
 *   `selection`, `attempts`, `retry`, `retry_predicted_time_ns`,
 *   `first_verdict`, `events`, `state`, `outcome`, `reason`, `evidence`,
 *   `qoi_verdicts` and `charges` (times in integer nanoseconds, work
 *   counts as integers, every double as a JSON number with its exact
 *   bits, enumerations by name).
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
 * and bit by bit (Json::Equals()), in four groups:
 *
 * - **strategy**: `selection` (every candidate, its prediction and the
 *   choice), the `candidate`, `card` and `coarse_steps` of each attempt,
 *   `retry` and `retry_predicted_time_ns`;
 * - **steps**: `events` and `attempts` (every solve's work, estimate,
 *   status, endpoint, samples and time);
 * - **verdict**: `state`, `outcome`, `reason`, `first_verdict`,
 *   `evidence`, `qoi_verdicts`, and the refusal of a refused request;
 * - **cost**: `charges` without `peak_memory_bytes`.
 *
 * The recorded event times are the replay's input: a stored time that
 * was changed is reproduced in the replayed events, and the change shows
 * where it has effects, in the time charged to the phases (cost) and in
 * the budget decisions it moves (steps, strategy, verdict).
 *
 * Peak memory is a measurement of the replaying process, not of the
 * request: it is kept in the record and not compared. A verdict that
 * depends on it (a memory budget between the two peaks) can differ, and is
 * then reported as a difference.
 *
 * **Calibration rows.** ExportCalibrationRows() writes CSV (RFC 4180, line
 * feed line ends): a header, then for each record, in order, one row per
 * attempt and target, or one row per target for a record without attempts
 * (a refused, infeasible or early cancelled request), or one row if it
 * also has no target. Every record gives rows, whatever its outcome:
 * failed, refused and rejected requests included. The columns are
 *
 * `rows_version, record_version, record, attempt, card, coarse_steps,
 * target, qoi, tolerance, predicted_estimate, estimate, met,
 * predicted_weighted_work, weighted_work, attempt_time_ns, wall_time_ns,
 * state, outcome, reason, refusal`
 *
 * `rows_version` is CalibrationRowsVersion() in every row. An absent value
 * is an empty field: `attempt` (from 0), `card`, `coarse_steps`,
 * `predicted_estimate` (the predicted estimate of the target by the
 * attempt's candidate), `estimate` (step doubling of the attempt;
 * empty when unavailable), `met` (`true` or `false` from the verdict's
 * judgement of the target, only in the rows of the last attempt),
 * `predicted_weighted_work` (the candidate's), `weighted_work` (the
 * attempt's accepted solves weighted with the selection's weights) and
 * `attempt_time_ns`. `state`, `outcome` and `reason` are the request's;
 * for a refused request `refusal` is the error code (ErrorCodeName()),
 * `outcome` is `failed`, and `state` and `reason` are `invalid_request`
 * for ErrorCode::kInvalidArgument and `internal_error` otherwise. Doubles are
 * written in the shortest form that reads back as the same double.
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
 * @brief The record of a request that RunOde() ran.
 * @param[in] id The record's id.
 * @param[in] cards The cards given to RunOde().
 * @param[in] request The request given to RunOde().
 * @param[in] result Its result.
 * @return The record; kInvalidArgument if the id is not an identifier, a
 *   double of the request or result is not finite, or an enumeration
 *   holds a value outside it; kAllocation.
 * @note Thread-safe for distinct arguments; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<Json> MakeRunRecord(std::string_view id,
                                         std::span<const MethodCard> cards,
                                         const OdeRunRequest& request,
                                         const OdeRunResult& result) noexcept;

/**
 * @brief The record of a request that RunOde() refused.
 * @param[in] id The record's id.
 * @param[in] cards The cards given to RunOde().
 * @param[in] request The request given to RunOde().
 * @param[in] refusal The status RunOde() returned; not Ok.
 * @return The record; kInvalidArgument if the refusal is Ok, the id is not
 *   an identifier, a double of the request is not finite, or an
 *   enumeration holds a value outside it; kAllocation.
 * @note Thread-safe for distinct arguments; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<Json> MakeRefusedRecord(std::string_view id,
                                             std::span<const MethodCard> cards,
                                             const OdeRunRequest& request,
                                             const Status& refusal) noexcept;

/**
 * @brief Writes a record as canonical JSON text (WriteJson()).
 * @param[in] record A record.
 * @return The text; the refusal of ReadRunRecord()'s checks for a document
 *   that is not a record; kAllocation.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<std::string> WriteRunRecord(const Json& record) noexcept;

/**
 * @brief Reads a record.
 * @param[in] text JSON text.
 * @return The record; kEncoding for text that is not JSON (ParseJson()),
 *   or a document whose `format` is not RunRecordFormat() or that lacks a
 *   member, has another member, or has a member of the wrong kind or out of
 *   its domain in `id`, `cards`, `request` or the top level of `run`, or
 *   has neither or both of `refusal` and `run`; kVersion for another
 *   `version`; kAllocation.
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
  /// The members of `run` (or `refusal`) that differ, in key order.
  std::vector<std::string> differences;
  /// The record of the replay, with the stored record's id.
  Json replayed;
  /// The result of the replay; none if RunOde() refused the request.
  std::optional<OdeRunResult> result;

  /**
   * @brief Whether the replay is bit-identical in every group.
   * @return True when strategy, steps, verdict and cost are identical.
   */
  [[nodiscard]] bool identical() const noexcept {
    return strategy_identical && steps_identical && verdict_identical &&
           cost_identical;
  }
};

/**
 * @brief Replays a record (see the file description).
 * @param[in] cards The cards; their ids must be the record's `cards`.
 * @param[in] record A record (ReadRunRecord()'s checks apply).
 * @return The report; the refusal of ReadRunRecord()'s checks;
 *   kInvalidArgument if the ids of `cards` differ from the record's;
 *   kAllocation. A replay that differs is a report, not an error.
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
 *   record by ReadRunRecord()'s checks, or kEncoding if a member that a
 *   row reads is missing or of the wrong kind; kAllocation.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<std::string> ExportCalibrationRows(
    std::span<const Json> records) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_RECORD_RECORD_H_
