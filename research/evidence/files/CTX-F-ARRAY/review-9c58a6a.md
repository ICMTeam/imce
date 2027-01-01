SUBJECT: c6cf4fbc84c0192805fc9be2de0c46eef3d3579d70b5247d6da6517dc3eab5eb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| EVD-ARRAY-REVIEW-11 reported no blocking findings | No action required |
| Previous pending round 4 evidence | Fixed. Round 4 was recorded and the node glued. |
| Review of `a3ed38d` F1 — Toolkit command selects GPU tests | Fixed. The corrected command uses `--test-dir` and a single exclusion expression. |
| New F2 — Toolkit coverage is overstated | Open, blocking |

## Blocking finding

**F2 — `research/claims/CLM-ARRAY-SPACES.yaml:46–47`**

The claim states that the toolkit run covers “the tests without the gpu label”. The corrected toolkit command excludes three labels, `^(once|docs|gpu)$`.

**Failing scenario.** Both CUDA presets require Doxygen (`cmake/presets/base.json:17`). The registered `imce.foundation.array.docs` test carries `foundation;docs` (`foundation/array/CMakeLists.txt:132–143`). It has no `gpu` label, yet the toolkit command excludes it and the device command selects only GPU tests. Consequently, neither record covers this test in either CUDA configuration.

**Fix.** Narrow the sentence to say that the toolkit run covers the build and tests carrying none of the `once`, `docs` or `gpu` labels, while the device run covers GPU-labelled tests. The corrected commands can remain unchanged.

## Remaining verification

- Both CUDA presets select the runtime, architecture 86 and g++-14 host compiler. The toolchain pins nvcc 12.9.86 and g++-14 14.3.0.
- The corrected commands separate GPU execution from toolkit execution. Both registrations of each CUDA array test carry the `gpu` label and require device execution.
- A1 and A2 retain their interface probes, independent expected values, parameterised tests and refusal checks. No array test was weakened.
- The nested scalar additions belong to CTX-F-SCALARS. No new array-layer or engine-invariant violation was found.

## Non-blocking evidence status

Replacement results, fresh integration evidence covering `foundation`, and prerequisite re-verification remain pending as scheduled. Historical CUDA 13.3 results cannot establish the revised claims.

Reviewed the committed changes, messages, brief, code, tests and records without building or running CTest.

VERDICT: return
