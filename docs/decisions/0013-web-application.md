# 0013. Local web application architecture

| | |
|---|---|
| Status | Proposed |
| Date | 2026-12-04 |
| Unit | S0.2 |
| Supersedes if accepted | PLAN decision 2 in part (where Python may be used) |

## Context

- The release baseline includes a local web simulation platform with a
  minimal closed loop and replay (`docs/PLAN.md` section 3).
- PLAN decision 2 limits Python to model training, bindings and
  repository tooling.
- The engine must give the same numbers with or without a viewer
  (PLAN rule R11), and a slow browser must never slow a solve.
- One developer builds the platform alongside the numerical track. The
  platform must not add a build toolchain or a dependency at PC1.

## Options

| Option | For | Against |
|---|---|---|
| Embed an HTTP server in the engine | One process | Protocols enter the core targets; a crash takes the server down |
| Python bindings called in-process by a service | Fast, typed | Bindings are an extension; a solver crash kills the service |
| Service runs the CLI as a subprocess; events through a job directory | Same executable as the CLI; isolation; replay by re-reading a file | Event latency of a file append; one process per job |

## Decision (proposed: subprocess and job directory)

1. **Placement.** The web platform is an application outside the four
   core targets: `apps/web/service/` (local application service) and
   `apps/web/ui/` (static pages). The CLI lives in `apps/cli/`.
   Python may be used for the local application service. It does not
   enter the four core targets.
2. **One entry point.** The service runs the `imce` CLI as a subprocess
   on a validated specification. CLI and web therefore run the same
   executable. Cancelling a job is a signal to the subprocess.
3. **Job directory.**

   ```text
   <jobs>/<job_id>/
     spec.json        validated problem specification
     events.jsonl     append-only progress and preview stream (may drop frames)
     record.json      run record: the authoritative result
     fields/          optional saved field frames referenced by the record
     status.json      service-side job state
     assistant.jsonl  optional assistant log, without secrets (ADR 0014)
   ```

   Service job states (`queued`, `running`, `cancelling`, `finished`,
   `failed`, `cancelled`) are separate from the numerical outcome in the
   run record.
4. **Core seam.** Each solver's public `Solve` accepts an optional step
   observer (step number, simulation time, read-only state view). The
   engine's `run` accepts an optional, technology-neutral event sink.
   The CLI gains `--job-dir`. These are the only core changes, made in I1.
5. **Events.** The CLI appends events to `events.jsonl` with bounded
   writes and a sequence number. The service streams them with
   Server-Sent Events and resumes from a sequence number. Replay re-reads
   the file. The event schema is drafted in I1.7 and is not part of the
   three contracts.
6. **Throttling and preview budget.** The event adapter limits snapshots
   per unit of wall time and points per frame. With preview enabled a
   capped fraction of the request budget is reserved and frames beyond it
   are dropped. The fraction is calibrated on the designated test host
   and frozen in the calibration record before trials. Preview cost is charged to the request (R10).
   Whether preview is on, and its reserved fraction, are fixed when the
   request is submitted and written to the run record. Subscribing,
   disconnecting, reconnecting, a slow client or the drawing rate change
   only which frames are delivered, never the reserve, the strategy, the
   steps or the verdict.
7. **Browser-side visualisation.** Pages use plain JavaScript with Canvas
   or SVG and no build tool. They interpolate and downsample for display
   only.
8. **No new dependency at PC1.** The service uses the Python standard
   library. A framework or chart library needs ADR 0003's process.
9. **Security.** Bind to 127.0.0.1 by default. The service creates job
   IDs, accepts only data that `imce validate` accepts, and never accepts
   a path, shell command or code. Network access needs a separate
   decision on authentication and isolation.
10. **Cancellation.** The solver checks for cancellation between steps,
    writes a record with reason code `cancelled` and never aborts a device
    operation that cannot be interrupted safely.

## What this record does not claim

- A synchronous file append is bounded, not non-blocking. A full or slow
  disk can still delay a step. I1.7 measures the cost per event.
- A null observer is expected to cost one branch per step. "Zero
  overhead" is a measurement to make in I1.7, not a property assumed here.
- Under a binding wall-clock budget, a request submitted with preview
  can select a different candidate from the same request submitted
  without it, because the reserve shrinks the remaining time. These are
  two different requests. Identical strategies with and without preview
  are required only when the budget does not bind. For one submitted
  request, the algorithm parameters, step sequence and error verdict
  never depend on who watches it or how (R11).

## Conditions for acceptance

Decided under ADR 0015 in M0.1, before W1.1 starts: Claude proposes it,
and Codex's independent review verifies:

- the boundary of item 6: preview and its reserve fixed at submission
  and recorded; viewers affect only delivered frames;
- the PC1 verification below, including the binding-budget case.

## Consequences

- PLAN decision 2 is amended to allow Python for the local application
  service, once accepted.
- Units W1.1–W1.3 (PC1) are specified in M0.1 against this draft and
  approved at M0. They start in W12, and only after this record is
  accepted.
- Product checkpoints follow the mathematical gates by three weeks
  (`docs/roadmap/README.md`). A late checkpoint does not reopen a gate.

## Verification (PC1)

- The same specification through CLI and web gives the same strategy,
  step count and verdict.
- With the observer on and off, the numerical results are bitwise equal.
- A long job streams; a stalled client and a reconnect do not change
  the solve; a cancelled job leaves a valid record.
- With a controlled clock and a binding budget, one request submitted
  with preview runs with no subscriber, one subscriber, a slow
  subscriber and a reconnecting subscriber. Strategy, step sequence,
  numbers and verdict are identical in all four; only delivered frames
  differ.
- Total time, extra peak memory and snapshot latency with preview off and
  on are measured and reported.
