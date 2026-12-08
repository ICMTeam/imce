# Roadmap

This page owns the build order, first consumers, capacity, critical path
and cut order. Gates, checkpoints and package status are in
[PLAN.md](../PLAN.md) sections 7, 8 and 11; unit specifications are in
[tasks/](../tasks/README.md). Every figure here is an estimate in
unit-days (one assistant-day of implementation and local verification),
not a commitment. They are re-estimated at M0 from measured throughput.

## 1. Two tracks

| Track | Content | Rule |
|---|---|---|
| **N · Numerical computation and engine** | Foundation, kernels, solvers, engine, CLI, event seam | Critical path; decides the gates |
| **P · Products and AI** | Web (W), assistant (A), learning experiment (L) | Consumes only the public entry and job directories; never blocks N; yields first when capacity is short |

The two assistant slots (PLAN 9.2) let N and P run side by side.
Technical decisions are delegated (ADR 0015). The bottlenecks are
independent review, the lead's merges and the lead's GPU runs.

## 2. Phase 0 (W1–W4): only what M1 needs

| Unit(s) | Content | Estimate |
|---|---|---:|
| Decisions | ADR 0011 on merge of S0.2. ADR 0015 in a separate lead-authorised adoption PR. Then 0012 in S0.3, 0003 in S1.2 and 0005 in S5.1. | — |
| Records of S0.1, S1.1, S0.2; S4.2 after its watched run | Resolve open findings, then Record | 1.25 |
| S0.2 | This planning baseline | 1.5 |
| S0.3 | ADR 0012 evidence: prototype B compile model on the real toolchain | 1.5 |
| S1.2, S1.3 | ADR 0003 with the portable-layer comparison; MdeCpp licence and provenance | 2.5 |
| S2.2 | Repository rules and policy checks | 1 |
| S3.1–S3.3 | Build skeleton, architecture tests, CPU CI | 5.5 |
| S3.4 | CUDA build path and manual GPU verification script | 1.5 |
| S4.1 | Workflow hardening, autopilot and unit-record skills to seven steps | 1 |
| S5.1–S5.3 | M1 minimal contracts and ADR 0005 | 4 |
| S6.1 | Reference survey and port map for M1 consumers only | 1 |
| S7.1, S7.4 | Catalogue v0 (1.5); frozen references for A, B, C, D1 and D2 with self-tests and the B cross-check (2.5) | 4 |
| M0.1 | Gate evidence and P1 unit specifications | 1 |
| **Total** | | **≈ 26** |

P0 contains no web or AI implementation. Deferred: MATLAB export harness
(S7.2), radiation and plasma exports (S7.3), BGK exact solutions, S4.4
recovery automation, self-hosted GPU runner. S6.2 is absorbed into S6.1.

## 3. Phase 1 (W5–W13) and PC1 (W12–W16)

N track:

| Unit | Content | Estimate |
|---|---|---:|
| F3.1 | Execution contract | 2 |
| F3.2 | Both conformance prototypes, CPU and RTX 3060 | 3 |
| F1.1 | Owning arrays and views | 3 |
| F4.1, F5.1 | Input reading; run-record writing | 4 |
| I1.1, I1.2 | FE; BE and scalar Newton | 4 |
| I1.3 | Heun–Euler 2(1) | 1.5 |
| I1.4 | `solvers/ode` and observations | 2 |
| I1.5 | Step doubling on the observation set, embedded local control, effectivity evaluation | 3 |
| I1.6 | Method cards, rule selection, work model, record | 3 |
| I1.7 | Comparison, failure, replay, CLI, event seam and job directory | 3 |
| S4.3 | Baseline-side scope check script | 1 |
| F7.1, M1.1 | Hardening; gate report and P2 units | 3 |
| **Total** | | **≈ 32.5** |

Removed from the earlier outline: F1.2 (dense provider, no consumer) and
most of S4.3/S4.4.

P track (PC1), specified in M0.1 and approved at M0 (W4); implemented
in W12–W16, each unit only after ADR 0013 (W) or 0014 (A) is accepted:

| Unit | Content | Estimate |
|---|---|---:|
| W1.1 | Local service: jobs, event push, cancel, record reading | 2 |
| W1.2 | Page: form, live curve, strategy and evidence panel, replay | 3 |
| W1.3 | CLI/web consistency, slow client, long-job streaming, cancel and reconnect tests | 1.5 |
| A1.1 | Provider adapter interface, tool protocol, test double | 2 |
| A1.2 | Specification drafts, record explanations, assistant panel | 2 |
| A1.3 | Failure paths, AI off, data-boundary checks, real demonstration | 1.5 |
| **Total** | | **≈ 12** |

## 4. Year estimate

| Phase | Weekdays | N track | P track | Total |
|---|---:|---:|---:|---:|
| P0 | 20 | 26 | 0 | 26 |
| P1 (with PC1) | 45 | 32.5 | 12 | 44.5 |
| P2 (with PC2) | 65 | 36 | 9 | 45 |
| P3 (with PC3) | 65 | 33 | 12 | 45 |
| P4 (with PC4) | 45 | 23 | 5.5 | 28.5 |
| P5 (with PC5) | 20 | 4 | 4 | 8 |
| **Total** | **260** | **154.5** | **42.5** | **197** |

- The earlier plan carried about 167.5 unit-days. Trimming P0 and the GPU
  scope and adding web, AI and estimators gives a net increase of about
  29.5 (about 18 %); the P track is 42.5 of the total.
- About 100 units a year each need an independent review and a lead
  merge. With technical decisions delegated (ADR 0015), the lead's part
  per unit is the exact-SHA merge check, not specification approval or
  mathematical decisions.
- The tightest window is W12–W16: N hardening, gate M1, the start of P2
  and PC1 overlap.
- Verdict: feasible only with the two-track rule, the checkpoint lag and
  the cut order below, and with no margin. If the lead does not accept
  the cut order, move dates or narrow scope rather than weaken a gate.

## 5. Critical path

N track: decisions D1–D4 → S3.1 → S3.2 → S3.3 → S5 → M0.1 → F3 → F1 →
I1 → B1 → C1 → K4/K5/R1 → H1.

S4.2 holds one slot until its valid Record merges. Its accepted watched
run (T9′) needs S4.1 (task index, Order of work). Until then one slot works,
so within P0 the longest chain is
S2.2 → S0.3 → S1.2 → S3.1 → S4.1 → S3.2 → S3.3 → S5.1 → S5.2 → S5.3 →
M0.1, 15.5 unit-days, with S3.2 as the watched unit. S1.2 reuses the
S0.3 prototype layout, S0.3 decides ADR 0012, which must be in force
before S1.2, and ADR 0003 before S3.1. Each of the
eleven units also needs a review, merge and Record in series, so the
chain exceeds the 20 weekdays and M0 is at risk from the start. S7 no
longer waits for S5 and runs in the second slot once S4.2 is recorded.
The M0 target is kept provisionally. At the end of W2 Claude
reforecasts it from measured review and merge turnaround; keeping or
moving the date is the lead's.

## 6. Cut order

Assess at each phase midpoint. When the forecast slip reaches two weeks,
give up, in this order:

1. The small AI-enhanced numerics experiment (already an extension).
2. GPU performance tuning and additional interfaces.
3. L3: the learned predictor is reported only, never wired into production.
4. A track: the assistant shrinks to record explanation; natural-language
   drafting waits.
5. W track: keep live views and replay; comparison views and export wait.
6. A third kinetic composition or additional sweep points.

**Never cut:** a posteriori error assessment, independent verification,
E1–E5 and R8–R11, security constraints, and the hardening week before
each gate. A cut to the release baseline needs the lead's approval.

## 7. Decisions

ADR 0015 delegates technical decisions to Claude (proposal) and Codex
(independent verification). The lead owns scope, dates, resources,
external commitments and authorisations. Each decision is taken when its
prerequisite exists, not before.

| # | Decision | Owner | Recorded in | Prerequisite | State |
|---|---|---|---|---|---|
| D1 | Mathematical route and release scope: ODE → elliptic → evolution → kinetic, one grey radiation baseline | Lead (scope) | ADR 0011 | — | Accepted, effective on merge of S0.2 |
| D2 | Execution model and GPU scope: option C, rule text, gate table, manual GPU verification | Claude, Codex | ADR 0012 | S0.3 evidence | Proposed; decided in S0.3. Blocks S1.2, S3.1, S3.2, S3.4, F3 |
| D3 | Third-party dependencies, including the portable layer | Claude, Codex; spending by the lead | ADR 0003 | S1.2 comparison; D2 | Decided in S1.2. Blocks S3.1, F3 |
| D4 | Contracts: incremental; evidence semantics, outcomes and cancellation as in error-and-cost.md | Claude, Codex | ADR 0005 | S5.1 | Decided in S5.1. Blocks S5.2, S5.3 |
| D5 | Module baseline: 27 logical modules and the documentation changes | Claude, Codex | This planning PR | Review of PR #4 | Decided here; in force on merge |
| D6 | M1 mathematical acceptance: FE, BE, Heun–Euler; a posteriori estimates; no forced switch | Claude, Codex | `mathematics/benchmarks.md` | Review of PR #4 | Decided here; in force on merge |
| D7 | Cost objective: rank on work early, measured time once distinguishable | Claude, Codex | PLAN 4.1 | Review of PR #4 | Decided here; in force on merge |
| D8 | Applications boundary: subprocess and job directory, Python for the local service, three-week checkpoint lag | Claude, Codex | ADR 0013 | M0.1 specifies W1.1–W1.3 | Proposed; decided in M0.1, before W12 |
| D9 | AI scope, provider and data boundary | Claude, Codex; the provider's spending, account and data terms by the lead | ADR 0014; a provider record before A1.3 | M0.1; A1.1 for the allow-list | Proposed; decided in M0.1; provider record before A1.3 |
| D10 | Learning threshold: pre-registered metrics and improvement margin | Claude, Codex; lead sets production margin | `mathematics/learning-experiment.md` | L1, before training or access to held-out data | Open; decided in L1 |
| D11 | Scope and date: the 18 % increase, the cut order, the M0–M5 dates | Lead | PLAN 3, 7, 11 | Claude's reforecast at the end of W2 and at each phase midpoint | M0 kept provisionally; cuts within the extensions are prioritisation (Claude, Codex); a release-baseline cut or a date change is the lead's |
| D12 | Governance: delegated decisions; fixed reusable workspaces; trusted hosted CI or a separately authorised worker; one in-flight rule held until the Record is merged; S4.2's replacement T9′; S0.1, S1.1 and S0.2 recorded first | Lead (delegation); Claude, Codex (procedure) | ADR 0015; task index; S4.2 | Separate authorised adoption of 0015 after PR #4 | Proposed. The launcher awaits T10/T11 and security authorisation. T9′ acceptance follows S4.1. Spending on branch protection is the lead's decision. |

Development is ready when this planning PR is merged, D1 and D5–D7 are
in force, ADR 0015 and D12 have separately met their adoption conditions, valid Records of S0.1, S1.1 and S0.2 are merged into
`main`, and reviewed S3.1 and S5 specifications exist in `docs/tasks/`.
D2–D4 are taken by P0 units in order, and unit admission enforces them.
S4.2 is not a readiness condition: it stays `In review` in one slot, so
development starts with one slot, and its Record follows the watched run
of T9′ after S4.1. Both slots are available after that Record.

## 8. Notes from reconciling the baseline

- S7.1 depended on S5.1 and S6.1, putting S7.4 on the P0 critical chain
  (18.5 unit-days at `b5df06b`). The exact references need neither, so
  S7.1 now depends only on S2.1.
- S1.2 carries both the P0 libraries that S3.1 needs (test framework,
  JSON) and the portable-layer comparison. If the comparison delays
  ADR 0003, the portable layer can be decided in a separate record
  before F3.1 instead of holding S3.1.
- The assistant's provider is chosen in a separate record after ADR
  0014 and before the real adapter and demonstration of A1.3; A1.1 and
  A1.2 use the test double. Without it PC1 has only the test double.
- ADR 0010 names S4.3 and S4.4 as its rollout. S4.3 is now a one-day
  baseline-side scope check and S4.4 is deferred; until a later record
  amends ADR 0010's rollout, the lead retains credentials and checks base-side scope, independent
  ACCEPT, passing CI and approvals at the exact base/head (PLAN 9.1). Accepted records are not edited.
- The fixed development workspace (PLAN 9.2, AGENT_GUIDE section 13)
  keeps what ADR 0010 decides: specifications from the reviewed base,
  evidence bound to exact heads, records from a clean working tree as
  their own pull request, reports outside tracked sources. Its option
  "isolated worktrees" is met by a development workspace separate from
  the lead's main checkout, with candidate code tested only in an
  independently approved worker; ADR 0010 does not require a folder per unit. ADR
  0015 records this reading (D12).
