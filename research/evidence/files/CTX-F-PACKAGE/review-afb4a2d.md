SUBJECT: 8f11686c8da76b1d0df9b8cdf5953c708ac3e677105bfb0502b1ad86f18f94eb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | Scratch directory remains inside the fixture exclusion. |
| 2. UBSan and coverage flags rejected | Fixed | Corrected flags remain unchanged. |
| 3. Component build type omitted | Fixed | Component configurations retain the outer build type. |
| 4. Incomplete provider coverage | Fixed | All seven providers retain individual and combined coverage. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member-by-member comparisons remain intact. |
| 6. False-valued component names | Fixed | Required flags are now read by value. Explicit list lengths and both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | The all-layers request still checks all seven absent providers. |
| Non-blocking CMake version attribution | Fixed | Corrected attribution remains unchanged. |
| Opt-in route, CUDA deferral and baselines | Fixed | Previously satisfactory and unchanged. |
| Ownership and outstanding evidence | Open | Ownership remains sound. Fresh passing test and integration evidence remain due before glue. |

## New blocking finding

**1. The revised preset claim incorrectly reports passing package tests.**

`research/claims/CLM-PACKAGE-PRESETS.yaml:37–40` says the package tests passed in all four completed preset trials. Three available remote trial logs contradict that statement.

| Trial log under `.imce-evidence/CTX-F-PACKAGE/` | Failure lines |
|---|---|
| `trial4-imce-ubsan-0.log` | 879–881 |
| `trial4-imce-coverage-0.log` | 879–881 |
| `trial4-imce-openmp-0.log` | 881–883 |

Each reports `imce.package.components` failing because the required `x-NOTFOUND` request unexpectedly succeeded. Each reports one failure among 186 tests. The ASan trial passed its package tests at `40c2ffe`, before that regression case existed.

The implementation correction in `afb4a2d` addresses the failure by inspection. It cannot retroactively establish that those trials passed.

**Fix:** Amend the claim to report the three component-test failures and distinguish the earlier ASan trial. Alternatively, rerun the affected presets on the corrected implementation and accurately distinguish those results from the earlier failures.

## Non-blocking observations

- The required-component correction preserves optional-component behavior. The existing regression at `tests/package/package_test.cmake:271` independently requires rejection with the expected diagnostic.
- The TSan and LSan trial logs corroborate the reported allocation-test linker collisions.
- `EVD-PACKAGE-REVIEW-3` correctly records the preceding acceptance, commit and subject. Its stored report matches the recorded SHA-256.
- The incremental diff stays within declared outputs and node records. No test was weakened, and no new layer or engine-invariant violation was found.
- Both claims remain proposed. Fresh remote passing evidence and an integration result explicitly covering `cmake` remain required before glue.

Reviewed commits `3797fc0ec869` and `afb4a2d793a1` against `c829f68de5d5` by inspection. The generated brief matches the requested subject. No project build or CTest execution was performed.

VERDICT: return
