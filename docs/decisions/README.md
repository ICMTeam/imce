# Decision records

A decision record is needed for any change to the decisions, the scope, the
layer rules, the contract schemas, the third-party dependencies or the port
map (PLAN.md section 9.5).

- Until ADR 0015 is effective, the lead retains acceptance authority
  under the merged baseline. Its proposed process below applies on
  adoption. PR #4 leaves 0015 Proposed. After that merge only the lead
  can commission the separate adoption PR described in ADR 0015.
- Copy `0000-template.md` to the next free number.
- Technical records follow ADR 0015: Claude proposes, with problem,
  alternatives, evidence, decision, rationale, independent review, and
  risks and verification status. Draft with `Proposed`. A producer with
  the required evidence requests `Accepted on merge` in the ADR and
  index. Independent ACCEPT and approval for publication are external
  records bound to the final diff. Only the authorised merge to main
  makes that choice effective for consumers. Historical `Accepted`
  records on trusted main retain their meaning.
  Records on matters the lead owns (ADR 0015, Part A item 1) are drafted
  `Proposed` and wait for the lead.
- A record is not edited after it is accepted. A later record supersedes it,
  in whole or in part; the index notes the partial supersession.

| No. | Title | Status | Date | Unit |
|---|---|---|---|---|
| [0001](0001-founding-decisions.md) | Founding decisions | Accepted; decision 8 superseded in part by 0011 | 2026-12-04 | S2.1 |
| [0002](0002-toolchain-platforms-conventions.md) | Toolchain, platforms and conventions | Accepted | 2026-12-04 | S1.1 |
| 0003 | Third-party libraries | to be drafted | | S1.2 |
| 0004 | MdeCpp licence and provenance | to be drafted | | S1.3 |
| 0005 | Engine contracts v0 | to be drafted | | S5.1 |
| 0006 | Port map | to be drafted | | S6.1 |
| 0007 | Benchmark list v0 and reference data policy | to be drafted | | S7.1 |
| [0008](0008-autonomous-runs.md) | Autonomous runs | Accepted; partial supersession proposed in 0015 | 2026-12-04 | S4.2 |
| [0009](0009-vertical-integration.md) | Integrate the strategy loop before expanding the kernels | Accepted; superseded in part by 0011 | 2026-12-04 | S0.1 |
| [0010](0010-trusted-unit-workflow.md) | Bind unit execution and evidence to reviewed revisions | Accepted; partial supersession proposed in 0015 | 2026-12-04 | S0.1 |
| [0011](0011-multiscale-foundations.md) | Temporal and spatial multiscale foundations before kinetic applications | Accepted (effective on merge of S0.2); item 4 partial supersession proposed in 0015 | 2026-12-04 | S0.1, S0.2 |
| [0012](0012-hybrid-execution.md) | CPU/CUDA hybrid execution architecture | Proposed | 2026-12-04 | S0.2, S0.3 |
| [0013](0013-web-application.md) | Local web application architecture | Proposed | 2026-12-04 | S0.2 |
| [0014](0014-ai-architecture.md) | AI architecture | Proposed | 2026-12-04 | S0.2 |
| [0015](0015-delegated-technical-decisions.md) | Delegated technical decisions and trusted execution | Proposed, not effective. Requires a separate lead-authorised adoption request. | 2026-12-07 | S0.2 |
