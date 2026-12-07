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

The two assistant slots (PLAN 9.2) let N and P run side by side. The
bottleneck is the lead: specification approval, review, merge and GPU
verification.

## 2. Phase 0 (W1–W4): only what M1 needs

| Unit(s) | Content | Estimate |
|---|---|---:|
| Decisions | ADRs 0011 (accepted), 0012, 0003, 0005, 0013 (lead) | — |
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
- About 100 units a year at half a lead-day each is about 50 lead-days
  of review and merge alone, before specification approval, gate reviews
  and mathematical decisions.
- The tightest window is W12–W16: N hardening, gate M1, the start of P2
  and PC1 overlap.
- Verdict: feasible only with the two-track rule, the checkpoint lag and
  the cut order below, and with no margin. If the lead does not accept
  the cut order, move dates or narrow scope rather than weaken a gate.

## 5. Critical path

N track: decisions D1–D4 → S3.1 → S3.2 → S3.3 → S5 → M0.1 → F3 → F1 →
I1 → B1 → C1 → K4/K5/R1 → H1.

S4.2 holds one slot until its watched run (T9′) has evidence, and that
run needs S4.1 (task index, Order of work). Until then one slot works,
so within P0 the longest chain is
S2.2 → S0.3 → S1.2 → S3.1 → S4.1 → S3.2 → S3.3 → S5.1 → S5.2 → S5.3 →
M0.1, 15.5 unit-days, with S3.2 as the watched unit. S1.2 reuses the
S0.3 prototype layout, S0.3 waits for the lead's authorisation, ADR 0012
must be accepted before S1.2 and ADR 0003 before S3.1. Each of the
eleven units also needs a review, merge and Record in series, so the
chain exceeds the 20 weekdays and M0 is at risk from the start. S7 no
longer waits for S5 and runs in the second slot once S4.2 is recorded.
Measure lead turnaround at the end of W2 and re-plan the M0 date or
scope with the lead.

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

## 7. Lead decisions

| # | Decision | Recommendation | Recorded in | Blocks | State |
|---|---|---|---|---|---|
| D1 | Mathematical route and release scope | ODE → elliptic → evolution → kinetic, one grey radiation baseline | ADR 0011 | Everything downstream | Accepted, effective on merge of S0.2 |
| D2 | Execution model and GPU scope | Option C; rule text; gate table; manual GPU verification | ADR 0012 | S0.3 (its authorisation), S1.2, S3.1, S3.2, S3.4, F3 | Proposed; S0.3 first needs the lead's authorisation of its method, source location and isolated build environment |
| D3 | Third-party dependencies | Choose the portable layer after a prototype; no new dependency for the PC1 web service and page | ADR 0003 | S3.1, F3 | To be drafted in S1.2 |
| D4 | Contracts | Incremental; evidence semantics, outcomes and cancellation as in error-and-cost.md | ADR 0005 | S5.2, S5.3 | To be drafted in S5.1 |
| D5 | Module baseline and S0.2 | 27 logical modules and the seven documentation changes | This planning PR | M0.1 | Awaiting merge |
| D6 | M1 mathematical acceptance | FE, BE, Heun–Euler; a posteriori estimates at M1; no switch required | `mathematics/benchmarks.md` | I1 specifications | In this PR |
| D7 | Cost objective | Rank on work early; measured time once distinguishable | PLAN 4.1 | I1.6 | In this PR |
| D8 | Applications boundary and checkpoints | Subprocess and job directory; Python for the local service; three-week lag | ADR 0013 | W track | Proposed |
| D9 | AI scope, provider and data boundary | Assistant in the baseline; learning as research delivery; provider chosen in a separate later record | ADR 0014 before A1; provider record before the real adapter (A1.3) | A and L tracks | Proposed; provider open |
| D10 | Learning threshold | Pre-registered metrics and improvement margin | `mathematics/learning-experiment.md` | L1 | Open |
| D11 | Scope and date | Accept the 18 % increase and the cut order, or change date or scope | PLAN 3, 7, 11 | Year plan | Open |
| D12 | Governance | Record S0.1, S1.1 and S0.2 first and S4.2 after its watched run; keep autopilot paused; lead supervision of publication until S4.3 and S4.4 are verified (ADR 0010); the replacement T9′ of S4.2 (a lead-watched run after S4.1); unified in-flight and admission rule, with a slot held until the Record is merged; no unreviewed code built or run on the GPU host; fixed workspaces and saved reviews as a reading of ADR 0010, not a new record; whether to upgrade the GitHub plan | Task index; S4.2; ADR 0010 note | New units | Rules and tools in this PR; records, the approval of T9′ and the ADR 0010 reading open |

Development is ready when D1–D5 are recorded, this planning PR is
merged, valid Records of S0.1, S1.1 and S0.2 are merged into `main`, and
approved S3.1 and S5 specifications exist in `docs/tasks/`. S4.2 is not
a readiness condition: it stays `In review` in one slot, so development
starts with one slot, and its Record follows the watched run of T9′
after S4.1. Both slots are available after that Record.

## 8. Notes from reconciling the baseline

- S7.1 depended on S5.1 and S6.1, putting S7.4 on the P0 critical chain
  (18.5 unit-days at `b5df06b`). The exact references need neither, so
  S7.1 now depends only on S2.1.
- S1.2 carries both the P0 libraries that S3.1 needs (test framework,
  JSON) and the portable-layer comparison. If the comparison delays
  ADR 0003, the lead can decide the portable layer in a separate record
  before F3.1 instead of holding S3.1.
- The assistant's provider is chosen in a separate record after ADR
  0014 and before the real adapter and demonstration of A1.3; A1.1 and
  A1.2 use the test double. Without it PC1 has only the test double.
- ADR 0010 names S4.3 and S4.4 as its rollout. S4.3 is now a one-day
  baseline-side scope check and S4.4 is deferred; until a later record
  amends ADR 0010's rollout, the lead's merge with an exact-SHA check
  (PLAN 9.4) is the control. Accepted records are not edited.
- The fixed development workspace (PLAN 9.2, AGENT_GUIDE section 13)
  keeps what ADR 0010 decides: specifications from the reviewed base,
  evidence bound to exact heads, records from a clean working tree as
  their own pull request, reports outside tracked sources. Its option
  "isolated worktrees" is met by a development workspace separate from
  the lead's main checkout; ADR 0010 does not require a folder per unit.
  So no superseding record is drafted; the lead confirms this reading
  (D12).
