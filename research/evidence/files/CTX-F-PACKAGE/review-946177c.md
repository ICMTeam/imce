SUBJECT: 09a6a886a4919529e5227d5714c5bf86aba135b314e17c1d387af1de9070526c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | Scratch directory remains inside the fixture exclusion. |
| 2. UBSan and coverage flags rejected | Fixed | Corrected flags remain unchanged. |
| 3. Component build type omitted | Fixed | Component configurations retain the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined coverage remains intact. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member-by-member comparisons remain intact. |
| 6. False-valued component names | Fixed | Required flags are read by value. Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All seven absent providers remain checked. |
| Non-blocking CMake version attribution | Fixed | Corrected attribution remains unchanged. |
| Opt-in route, CUDA deferral and baselines | Fixed | Previously satisfactory and unchanged. |
| Ownership and outstanding evidence | Open | Ownership remains sound. Fresh passing test and integration evidence remain due before glue. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed | The revised claim accurately distinguishes the ASan package pass from the three component failures. One new commit-attribution error remains below. |

## New blocking finding

**1. The revised claim attributes the UBSan trial to the wrong commit.**

`research/claims/CLM-PACKAGE-PRESETS.yaml:38–40` groups `imce-ubsan`, `imce-coverage` and `imce-openmp` under commit `3797fc0`. The remote trial logs establish different commits.

| Trial log under `.imce-evidence/CTX-F-PACKAGE/` | Actual commit |
|---|---|
| `trial4-imce-asan-0.log` | `40c2ffe` |
| `trial4-imce-ubsan-0.log` | `190315c` |
| `trial4-imce-coverage-0.log` | `3797fc0` |
| `trial4-imce-openmp-0.log` | `3797fc0` |

**Failing scenario.** The UBSan log identifies `190315c2e7017557888c219276438f72952224a9` at lines 1 and 7 and confirms the UBSan command at line 26. The distinction matters because `tests/package/package_test.cmake` changed between `190315c` and `3797fc0`, including stronger preset comparisons and all-layers provider assertions. The UBSan trial therefore exercised an earlier test implementation.

**Fix.** Attribute `imce-ubsan` to `190315c` and retain `3797fc0` for `imce-coverage` and `imce-openmp`. The reported component failures and subsequent correction at `afb4a2d` can remain unchanged.

## Non-blocking observations

- The six available preset trial logs corroborate the revised package-test outcomes and the TSan and LSan allocation-test linker failures.
- `EVD-PACKAGE-REVIEW-4` correctly records the preceding return, commit and subject. Its stored report matches the recorded SHA-256.
- The incremental diff changes only the preset claim and node records. No implementation or test changed, no test was weakened, and no new layer or engine-invariant violation was found.
- Both claims remain proposed. Fresh remote passing evidence and an integration result explicitly covering `cmake` remain required before glue.

Reviewed `946177c6700d` against `afb4a2d793a1` by inspection. The generated brief matches the requested subject. No project build or CTest execution was performed.

VERDICT: return
