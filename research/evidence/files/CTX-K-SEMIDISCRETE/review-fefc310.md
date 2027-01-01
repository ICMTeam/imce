SUBJECT: 7bd5392170a7dfa67e11e327fe05384ae55cb963c8697e3bfd1fd51a905c6263

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| EVD-SEMIDISCRETE-REVIEW-4 | No previous findings to resolve. |
| F1 — Valid uniform axes can fail conversion | New, blocking |
| F2 — Refusal checks omit four work counters | New, blocking |

## Blocking findings

**F1 — `kernels/space/semidiscrete/include/imce/kernels/space/semidiscrete.h:185–186`**

`MeshOf()` assumes every uniform `GridAxis` can be reconstructed by `MakeUniformMesh()`. The factories have different acceptance conditions.

Consider `MakeUniformAxis(1.0 - 0x1p-53, 1.0 + 0x1p-52, 2)`. Its three computed nodes are strictly increasing, with the interior node rounding to 1. The axis succeeds (`tensor_grid.h:441–449`).

However, `MakeUniformMesh()` computes a capacity of `floor((3 × 2^-53) / 2^-52) = 1` (`uniform_mesh.h:264–269`). Both new overloads consequently return `kInvalidArgument` before assembly, even with correctly sized host vectors and constant unit integrands.

This is an in-domain counterexample to `CLM-SEMIDISCRETE-ALGEBRA.yaml:48–58`. It involves neither overflow nor underflow.

**Fix:** Support these valid axes through an equivalent assembly path, or explicitly restrict both public contracts and the claim to axes accepted by `MakeUniformMesh()`, documenting the additional refusal. Add regression cases for both overloads.

**F2 — `kernels/space/semidiscrete/tests/semidiscrete_axis_test.cc:156–190`**

The claim at `CLM-SEMIDISCRETE-ALGEBRA.yaml:56–57` says the refusal tests demonstrate unchanged work. They inspect only three of seven `SpaceWork` counters.

For example, incrementing `work.linear_solves` on the empty-axis refusal would pass every assertion in `RefusesBeforeWork`. Resetting previously accumulated work would also escape detection because the fixture starts with zero counts.

**Fix:** Initialize all seven counters with nonzero values, preserve a snapshot, and use the existing `ExpectSameWork()` helper after each refusal. Check the output vectors after each call as well.

## Other review checks

- The migration claim correctly identifies both new assembly overloads and explicitly records that `SolveIterative()` remains unchanged. This agrees with `docs/PLAN.md` section 3.4 and the Krylov claim.
- The successful-path comparisons cover both axis factories, all claimed mesh sizes and intervals, the three coefficients, the cubic source, bitwise results and all seven work counters.
- The existing independent numerical references, A1 order tests and A2 residual-control tests remain unchanged. No existing test was weakened.
- Commit `e00dd57` stays within the node's outputs and claim records. No new layer or engine-invariant violation was found.
- The prior review report matches its recorded SHA-256. Replacement CPU and device evidence remains deferred to phase 2 as requested and is excluded from this verdict.

No additional non-blocking findings. Review was read-only. No project build or ctest was run.

VERDICT: return
