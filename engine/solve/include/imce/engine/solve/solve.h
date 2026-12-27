// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.solve: the public Solve entry, from the text of a problem
 *   specification to the record of its run.
 *
 * Solve() carries one request through
 * `read -> validate -> select -> run -> assess -> record`:
 *
 * 1. **Read and validate.** ReadProblemRequest() of engine.request reads
 *    the text and validates and normalises the problem specification
 *    (contract `problem_specification` of ADR 0005).
 * 2. **Map.** The request becomes a request of RunOde() (engine.run):
 *    its mode, its model, its devices by name (BudgetDeviceName()), one
 *    target per QoI in the order given (an `endpoint` QoI an `endpoint`
 *    target, a `samples` QoI a `sampled_max` target whose observation
 *    times are the QoI's, in the order given) and its budget. RunOde()
 *    runs at most one target of each QoI kind on one set of observation
 *    times, so a specification with two QoIs of the same observation is
 *    refused (the violation of keyword `supported` at the pointer of the
 *    second, `/qois/<k>`). Declared scales are validated (engine.request)
 *    and not passed on: the run takes the model's own scale.
 * 3. **Select, run and assess.** RunOde() with the caller's cards, clock,
 *    cancellation flag and step observer.
 * 4. **Record.** MakeRunRecord() of engine.record, with the request's id
 *    as the record's id and the caller's provenance, and its canonical
 *    text (WriteRunRecord()), which ReadRunRecord() reads back and
 *    ReplayRunRecord() replays. A request RunOde() refuses as invalid
 *    after it was read gets the record of MakeRefusedRecord().
 *
 * **Cost (R10).** Every cost from reading the text to `assessed` is in
 * the record's times. Solve() reads its clock first, before it reads the
 * text, and that reading is the reading of RunOde()'s `request_started`
 * event (the first reading RunOde() asks for is answered with it without a
 * new reading), so the record's times count from it. Reading, validation
 * and mapping lie in the interval from `request_started` to the next
 * event, which engine.run charges to the phase that event names:
 * `selection` when the request goes on to `selected`, `control` when it
 * stops at `request_started` (a cancellation requested before the call).
 * The record's wall time covers everything up to `assessed`, and the
 * budget's wall time limits it from the first safe point after
 * `request_started` (where the elapsed time already includes the reading).
 * The making and writing of the record after `assessed` cannot be in the
 * record itself; it is in SolveOutcome::total_time. Solve() reads the
 * clock exactly at these points: first; once validation ends
 * (SolveOutcome::read_time); at each event of RunOde() but the first; and
 * once at the end, after the record's text is written or, for a refusal or
 * a failure, before its terminal event (SolveOutcome::total_time). A time
 * that cannot be measured (a reading before the first one, or a difference
 * that does not fit Nanoseconds) fails the call with kInternal or
 * kOverflow; the `failed` event then has the elapsed time 0 when its own
 * time cannot be measured.
 *
 * **Events.** The sink receives every event of the call in order
 * (SolveEvent): the events of RunOde() as published, then, when the call
 * ends otherwise than with RunOde()'s `assessed`, one more event. Every
 * call publishes exactly one terminal event, and it is the last:
 *
 * - `assessed`, of RunOde(): the request ran, was cancelled (`stopped`
 *   then `assessed`, state `cancelled`) or was stopped by its budget; a
 *   failure to make the record after it is returned, not published;
 * - `refused`: the request was refused (unreadable text, a schema or
 *   semantic violation, another contract version, an unsupported QoI
 *   combination, or a refusal of RunOde() after `request_started`);
 * - `failed`: the call failed before `assessed` (invalid options, a
 *   failure of RunOde() that is not a refusal of the request, a failed
 *   allocation).
 *
 * **Inputs and callbacks (R11).** The text is read, and the cards and
 * the provenance are copied, before the first event: the run and the record
 * use the copies, so a sink or step observer that changes the caller's
 * text, cards or options changes nothing. The sink receives a copy of each
 * event and nothing it does is read back.
 *
 * No function throws. A failed allocation is reported as
 * ErrorCode::kAllocation.
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_SOLVE_SOLVE_H_
#define IMCE_ENGINE_SOLVE_SOLVE_H_

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/engine/catalog/catalog.h"
#include "imce/engine/record/record.h"
#include "imce/engine/request/request.h"
#include "imce/engine/run/run.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/records/schema.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce {

/**
 * @brief The kind of an event of Solve().
 * @ingroup imce_engine
 */
enum class SolveEventKind : std::uint8_t {
  kRun,      ///< An event of RunOde(), in SolveEvent::run.
  kRefused,  ///< `refused`: the request was refused; terminal.
  kFailed,   ///< `failed`: the call failed before `assessed`; terminal.
};

/**
 * @brief The name of an event kind: `run`, `refused` or `failed`.
 * @param[in] kind An event kind.
 * @return The name; empty for a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view SolveEventKindName(SolveEventKind kind) noexcept;

/**
 * @brief One event of Solve().
 * @ingroup imce_engine
 */
struct SolveEvent {
  /// The kind.
  SolveEventKind kind = SolveEventKind::kRun;
  /// 0 for the first event of the call, then consecutive; for a kRun event
  /// equal to `run.sequence`.
  std::uint64_t sequence = 0;
  /// The clock's reading at this event minus Solve()'s first reading; for
  /// a kRun event equal to `run.elapsed`; 0 for a `failed` event whose time
  /// cannot be measured.
  Nanoseconds elapsed{0};
  /// For kRun, the event of RunOde(); otherwise a default event.
  RunEvent run;
  /// For kRefused and kFailed, the code of the refusal or failure;
  /// otherwise ErrorCode::kOk.
  ErrorCode code = ErrorCode::kOk;
  /// Whether this is the call's terminal event: `assessed`, `refused` or
  /// `failed`. Exactly one event of a call is terminal, its last.
  bool terminal = false;
};

/**
 * @brief The function of a Solve() event sink: called with its data and a
 *   copy of the event, valid only until the call returns. Nothing it does
 *   is read back (R11).
 * @ingroup imce_engine
 */
using SolveEventFunction = void (*)(void* data,
                                    const SolveEvent& event) noexcept;

/**
 * @brief An optional event sink; none when `notify` is null.
 * @ingroup imce_engine
 */
struct SolveEventSink {
  /// Called once per event, in order, on the thread of Solve().
  SolveEventFunction notify = nullptr;
  /// Passed to `notify`.
  void* data = nullptr;
};

/**
 * @brief The options of Solve().
 * @ingroup imce_engine
 */
struct SolveOptions {
  /// The method cards (LoadMethodCatalog() of engine.catalog); at least
  /// one. They must outlive the call.
  std::span<const MethodCard> cards;
  /// The provenance of the record: `engine_version` not empty, `commit`
  /// 40 lower-case hexadecimal digits.
  RecordProvenance provenance;
  /// The clock; SteadyClock() when null. It must outlive the call.
  const Clock* clock = nullptr;
  /// The cancellation flag; none when null. It must outlive the call.
  const RunCancellation* cancellation = nullptr;
  /// The event sink.
  SolveEventSink sink;
  /// The step observer of every solve (RunControl::step_observer).
  OdeStepObserver step_observer;
};

/**
 * @brief Why a request was refused.
 * @ingroup imce_engine
 */
struct SolveRefusal {
  /// The refusal: kEncoding (unreadable text), kVersion (another contract
  /// version), kUnsupported (two QoIs of one observation) or
  /// kInvalidArgument (any other reason), with the first reason as its
  /// message.
  Status status;
  /// Every field-level reason: those of ReadProblemRequest(), the
  /// `supported` violations of the mapping, or, for a refusal of RunOde(),
  /// one violation with the empty pointer and the keyword `run`.
  std::vector<RecordViolation> violations;
};

/**
 * @brief What Solve() returns for a request it read or refused.
 * @ingroup imce_engine
 */
struct SolveOutcome {
  /// The refusal; none when the request ran.
  std::optional<SolveRefusal> refusal;
  /// The validated, normalised request; none when the text was refused
  /// before it was read as a request.
  std::optional<ProblemRequest> request;
  /// The record (engine.record): of the run, or of RunOde()'s refusal;
  /// none for a request refused before RunOde().
  std::optional<Json> record;
  /// The canonical text of `record` (WriteRunRecord()); empty when there
  /// is no record.
  std::string record_text;
  /// The result of RunOde(); none when it did not run to a result.
  std::optional<OdeRunResult> result;
  /// The time from Solve()'s first reading to the reading after
  /// validation: reading and validating the text, part of the record's
  /// interval from `request_started` to the next event when the request
  /// ran (charged to `selection`, or to `control` when it stopped at
  /// `request_started`).
  Nanoseconds read_time{0};
  /// The time from Solve()'s first reading to its last.
  Nanoseconds total_time{0};
};

/**
 * @brief Takes a problem specification to the record of its run (see the
 *   file description).
 * @param[in] specification The text of a problem specification document,
 *   UTF-8.
 * @param[in] options The cards, the provenance, the clock, the
 *   cancellation flag, the sink and the step observer.
 * @return The outcome: a record for a request that ran (completed,
 *   cancelled or stopped by its budget), a refusal for a refused request;
 *   kInvalidArgument if the options have no card or a malformed
 *   provenance; kInternal if the clock goes back and kOverflow if a time
 *   does not fit Nanoseconds; the failure of RunOde() that is not a refusal
 *   of the request; the failure of MakeRunRecord() or WriteRunRecord(); or
 *   kAllocation. A refused request is an outcome, not
 *   an error.
 * @note Not thread-safe for one sink or step observer; runs on the host
 *   only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<SolveOutcome> Solve(std::string_view specification,
                                         const SolveOptions& options) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_SOLVE_SOLVE_H_
