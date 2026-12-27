// SPDX-License-Identifier: Apache-2.0
// engine.solve: the public Solve entry (see solve.h).
#include "imce/engine/solve/solve.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/record/record.h"
#include "imce/engine/request/request.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/records/schema.h"

namespace imce {
namespace internal_engine_solve {
namespace {

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.solve: out of memory");
}

// A clock whose first reading is a reading taken earlier (Solve()'s first
// reading); every later reading is the underlying clock's. Monotonic, since
// the earlier reading is not later than any reading after it.
class FirstReadingClock final : public Clock {
 public:
  FirstReadingClock(const Clock& clock, Nanoseconds first) noexcept
      : clock_(clock), first_(first) {}
  FirstReadingClock(const FirstReadingClock&) = delete;
  FirstReadingClock& operator=(const FirstReadingClock&) = delete;
  FirstReadingClock(FirstReadingClock&&) = delete;
  FirstReadingClock& operator=(FirstReadingClock&&) = delete;
  ~FirstReadingClock() override = default;

  [[nodiscard]] Nanoseconds Now() const noexcept override {
    if (!served_.exchange(true, std::memory_order_acq_rel)) {
      return first_;
    }
    return clock_.Now();
  }

 private:
  const Clock& clock_;
  Nanoseconds first_;
  mutable std::atomic<bool> served_{false};
};

// Numbers the events of a call and keeps the terminal event last and
// unique.
class Publisher {
 public:
  explicit Publisher(SolveEventSink sink) noexcept : sink_(sink) {}

  // Publishes a copy of `event` with the next sequence number, unless the
  // terminal event was published.
  void Publish(SolveEvent event) noexcept {
    if (terminal_published_) {
      return;
    }
    event.sequence = next_;
    ++next_;
    terminal_published_ = event.terminal;
    if (sink_.notify != nullptr) {
      sink_.notify(sink_.data, event);
    }
  }

  [[nodiscard]] bool terminal_published() const noexcept {
    return terminal_published_;
  }

  static void ForwardRunEvent(void* data, const RunEvent& run) noexcept {
    auto* self = static_cast<Publisher*>(data);
    SolveEvent event;
    event.kind = SolveEventKind::kRun;
    event.elapsed = run.elapsed;
    event.run = run;
    event.terminal = run.kind == RunEventKind::kAssessed;
    self->Publish(event);
  }

 private:
  SolveEventSink sink_;
  std::uint64_t next_ = 0;
  bool terminal_published_ = false;
};

// The time from `first` to `now`: kInternal if the clock went back,
// kOverflow if the difference does not fit Nanoseconds.
Result<Nanoseconds> Since(Nanoseconds first, Nanoseconds now) noexcept {
  if (now < first) {
    return Status(ErrorCode::kInternal, "engine.solve: the clock went back");
  }
  // now >= first: the difference overflows only if first < 0 <= now.
  if (first.count() < 0 &&
      now.count() > std::numeric_limits<std::int64_t>::max() + first.count()) {
    return Status(ErrorCode::kOverflow, "engine.solve: the time overflows");
  }
  return now - first;
}

bool IsLowerHex(char c) noexcept {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

// Whether MakeRunRecord() accepts the provenance: engine_version a
// non-empty JSON string, commit 40 lower-case hexadecimal digits;
// kInvalidArgument if not, kAllocation.
Status MalformedProvenance() {
  return Status(ErrorCode::kInvalidArgument,
                "engine.solve: the provenance is malformed");
}

Status CheckProvenance(const RecordProvenance& provenance) noexcept {
  if (provenance.engine_version.empty()) {
    return MalformedProvenance();
  }
  if (const Result<Json> text = MakeJsonString(provenance.engine_version);
      !text.ok()) {
    return text.status().code() == ErrorCode::kAllocation
               ? text.status()
               : MalformedProvenance();
  }
  if (provenance.commit.size() != 40 ||
      !std::ranges::all_of(provenance.commit, IsLowerHex)) {
    return MalformedProvenance();
  }
  return {};
}

// The `supported` violations of a request: a second QoI of an observation
// RunOde() already has a target of.
std::vector<RecordViolation> UnsupportedQois(const ProblemRequest& request) {
  std::vector<RecordViolation> violations;
  bool endpoint = false;
  bool samples = false;
  for (std::size_t k = 0; k < request.qois.size(); ++k) {
    const bool is_endpoint =
        request.qois[k].observation == ObservationKind::kEndpoint;
    bool& seen = is_endpoint ? endpoint : samples;
    if (seen) {
      violations.emplace_back(
          "/qois/" + std::to_string(k), "supported",
          std::string("engine.solve: this build runs at most one QoI of "
                      "observation ") +
              (is_endpoint ? "endpoint" : "samples") + " per request");
    }
    seen = true;
  }
  return violations;
}

// The storage a request of RunOde() views.
struct MappedRequest {
  std::vector<std::string_view> devices;
  std::vector<SelectTarget> targets;
  std::vector<double> sample_times;
  OdeRunRequest run;
};

// Maps a validated request without unsupported QoIs (see solve.h, "Map").
// `mapped` must not move afterwards: its request views its vectors.
void Map(const ProblemRequest& request, MappedRequest& mapped) {
  for (const BudgetDevice device : request.budget.devices) {
    mapped.devices.push_back(BudgetDeviceName(device));
  }
  for (const RequestQoi& qoi : request.qois) {
    if (qoi.observation == ObservationKind::kEndpoint) {
      mapped.targets.push_back({SelectQoi::kEndpoint, qoi.tolerance});
    } else {
      mapped.targets.push_back({SelectQoi::kSampledMax, qoi.tolerance});
      mapped.sample_times = qoi.times;
    }
  }
  OdeRunRequest& run = mapped.run;
  run.mode = request.mode == ProblemMode::kBenchmark ? RequestMode::kBenchmark
                                                     : RequestMode::kNormal;
  run.model.epsilon = request.model.epsilon;
  run.model.initial_value = request.model.initial_value;
  run.model.start = request.model.start;
  run.model.end = request.model.end;
  run.devices = mapped.devices;
  run.targets = mapped.targets;
  run.sample_times = mapped.sample_times;
  run.budget.wall_time_seconds = request.budget.wall_time_seconds;
  run.budget.memory_bytes = request.budget.memory_bytes;
}

class Solver {
 public:
  Solver(std::string_view specification, const SolveOptions& options)
      : specification_(specification),
        options_(options),
        clock_(options.clock != nullptr ? *options.clock : SteadyClock()),
        publisher_(options.sink) {}

  Result<SolveOutcome> Run() {
    first_ = clock_.Now();
    // Snapshots taken before any callback runs (R11): the run, the record
    // and its provenance use these, whatever a callback does to the
    // caller's cards or options.
    cards_.assign(options_.cards.begin(), options_.cards.end());
    provenance_ = options_.provenance;
    if (cards_.empty()) {
      return Fail(
          Status(ErrorCode::kInvalidArgument, "engine.solve: no method card"));
    }
    if (Status status = CheckProvenance(provenance_); !status.ok()) {
      return Fail(std::move(status));
    }

    SolveOutcome outcome;
    std::vector<RecordViolation> violations;
    Result<ProblemRequest> read =
        ReadProblemRequest(specification_, &violations);
    const Result<Nanoseconds> read_time = Since(first_, clock_.Now());
    if (!read_time.ok()) {
      return Fail(read_time.status());
    }
    outcome.read_time = *read_time;
    if (!read.ok()) {
      if (read.status().code() == ErrorCode::kAllocation) {
        return Fail(read.status());
      }
      outcome.refusal = SolveRefusal{read.status(), std::move(violations)};
      return Refuse(std::move(outcome), read.status().code());
    }
    const ProblemRequest& request = outcome.request.emplace(*std::move(read));

    if (std::vector<RecordViolation> unsupported = UnsupportedQois(request);
        !unsupported.empty()) {
      Status status(ErrorCode::kUnsupported, unsupported.front().message);
      outcome.refusal = SolveRefusal{std::move(status), std::move(unsupported)};
      return Refuse(std::move(outcome), ErrorCode::kUnsupported);
    }
    return Execute(std::move(outcome));
  }

  // Reads the clock and publishes `failed`, unless the terminal event was
  // published (then nothing is read), and returns the failure.
  Status Fail(Status status) noexcept {
    if (!publisher_.terminal_published()) {
      const Result<Nanoseconds> elapsed = Since(first_, clock_.Now());
      PublishTerminal(SolveEventKind::kFailed, status.code(),
                      elapsed.ok() ? *elapsed : Nanoseconds(0));
    }
    return status;
  }

 private:
  // Maps the request of `outcome`, runs it and records it.
  Result<SolveOutcome> Execute(SolveOutcome outcome) {
    if (!outcome.request.has_value()) {
      return Fail(Status(ErrorCode::kInternal, "engine.solve: no request"));
    }
    const ProblemRequest& request = *outcome.request;
    MappedRequest mapped;
    Map(request, mapped);
    const FirstReadingClock run_clock(clock_, first_);
    RunControl control;
    control.clock = &run_clock;
    control.cancellation = options_.cancellation;
    control.sink = {&Publisher::ForwardRunEvent, &publisher_};
    control.step_observer = options_.step_observer;
    Result<OdeRunResult> run = RunOde(cards_, mapped.run, control);
    if (!run.ok()) {
      if (run.status().code() != ErrorCode::kInvalidArgument) {
        return Fail(run.status());
      }
      const std::string id = request.id;
      return RecordRefusal(std::move(outcome), id, mapped.run, run.status());
    }

    // `assessed` was published (the last event of a run): a failure from
    // here on is returned only, with no further reading.
    Result<Json> record =
        MakeRunRecord(request.id, provenance_, cards_, mapped.run, *run);
    if (!record.ok()) {
      return record.status();
    }
    Result<std::string> text = WriteRunRecord(*record);
    if (!text.ok()) {
      return text.status();
    }
    outcome.record.emplace(*std::move(record));
    outcome.record_text = *std::move(text);
    outcome.result.emplace(*std::move(run));
    const Result<Nanoseconds> total_time = Since(first_, clock_.Now());
    if (!total_time.ok()) {
      return total_time.status();
    }
    outcome.total_time = *total_time;
    return outcome;
  }

  // Records RunOde()'s refusal of a request it was given.
  Result<SolveOutcome> RecordRefusal(SolveOutcome outcome,
                                     const std::string& id,
                                     const OdeRunRequest& run_request,
                                     const Status& refusal) {
    Result<Json> record =
        MakeRefusedRecord(id, provenance_, cards_, run_request, refusal);
    if (!record.ok()) {
      return Fail(record.status());
    }
    Result<std::string> text = WriteRunRecord(*record);
    if (!text.ok()) {
      return Fail(text.status());
    }
    outcome.record.emplace(*std::move(record));
    outcome.record_text = *std::move(text);
    std::vector<RecordViolation> reasons;
    reasons.emplace_back("", "run", std::string(refusal.message()));
    outcome.refusal = SolveRefusal{refusal, std::move(reasons)};
    return Refuse(std::move(outcome), ErrorCode::kInvalidArgument);
  }

  // Reads the clock and publishes `refused` with `code`, the code of the
  // outcome's refusal; a time that cannot be measured fails the call.
  Result<SolveOutcome> Refuse(SolveOutcome outcome, ErrorCode code) {
    const Result<Nanoseconds> elapsed = Since(first_, clock_.Now());
    if (!elapsed.ok()) {
      PublishTerminal(SolveEventKind::kFailed, elapsed.status().code(),
                      Nanoseconds(0));
      return elapsed.status();
    }
    outcome.total_time = *elapsed;
    PublishTerminal(SolveEventKind::kRefused, code, *elapsed);
    return outcome;
  }

  // Publishes the terminal event `kind` (unless one was published).
  void PublishTerminal(SolveEventKind kind, ErrorCode code,
                       Nanoseconds elapsed) noexcept {
    SolveEvent event;
    event.kind = kind;
    event.elapsed = elapsed;
    event.code = code;
    event.terminal = true;
    publisher_.Publish(event);
  }

  std::string_view specification_;
  const SolveOptions& options_;
  const Clock& clock_;
  Publisher publisher_;
  Nanoseconds first_{0};
  std::vector<MethodCard> cards_;
  RecordProvenance provenance_;
};

}  // namespace
}  // namespace internal_engine_solve

std::string_view SolveEventKindName(SolveEventKind kind) noexcept {
  switch (kind) {
    case SolveEventKind::kRun:
      return "run";
    case SolveEventKind::kRefused:
      return "refused";
    case SolveEventKind::kFailed:
      return "failed";
  }
  return {};
}

Result<SolveOutcome> Solve(std::string_view specification,
                           const SolveOptions& options) noexcept {
  internal_engine_solve::Solver solver(specification, options);
  try {
    return solver.Run();
  } catch (const std::bad_alloc&) {
    return solver.Fail(internal_engine_solve::OutOfMemory());
  }
}

}  // namespace imce
