SUBJECT: c6cf4fbc84c0192805fc9be2de0c46eef3d3579d70b5247d6da6517dc3eab5eb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| EVD-ARRAY-REVIEW-11 reported no blocking findings | No action required |
| Previous pending round 4 evidence | Fixed. Round 4 was recorded and the node glued. |
| New F1 — Toolkit command selects GPU tests | Open, blocking |

## Blocking finding

**F1 — `research/claims/CLM-ARRAY-SPACES.yaml:46–50`**

The proposed toolkit and device commands do not produce the claimed test split.

Both CUDA test presets inherit `per-configuration` (`CMakePresets.json:68–69`), which excludes labels matching `^(once|docs)$` (`cmake/presets/base.json:74–80`).

The pinned CTest 4.4.4 appends the command-line `-LE gpu` expression to the preset exclusion. Multiple exclusion expressions must **all** match for a test to be excluded. See the [CTest command-line implementation](https://github.com/Kitware/CMake/blob/v4.4.4/Source/cmCTest.cxx#L1933-L1935) and [label-filter implementation](https://github.com/Kitware/CMake/blob/v4.4.4/Source/CTest/cmCTestTestHandler.cxx#L838-L898).

**Failing scenario.** `imce.foundation.array.array` carries `foundation;gpu` (`foundation/array/CMakeLists.txt:65–69`). It matches `gpu` but neither `once` nor `docs`, so the toolkit command selects it. With `CUDA_VISIBLE_DEVICES` empty and `IMCE_ARRAY_REQUIRE_DEVICE=1`, the device parameter of `ANewArrayIsZeroInItsLayout` requires successful device allocation (`foundation/array/tests/array_test.cc:69–76`). The toolkit run fails.

**Fix.** Run the toolkit tests without inheriting the preset exclusion, using `ctest --test-dir build/P --output-on-failure --no-tests=error -j 16 -LE '^gpu$'`, substituting the actual preset directory for `P`. Retain the device command. Apply the corrected command to both CUDA configurations before recording evidence.

## Remaining verification

- The CUDA presets correctly select the runtime, architecture 86 and g++-14 host compiler. The toolchain pins nvcc 12.9.86 and g++-14 14.3.0. The runner identifies both and the selected GPU.
- A1 and A2 retain their existing interface probes, independent expected values, parameterised execution and refusal checks. No array test was weakened.
- The nested `foundation/array/scalars` additions belong to CTX-F-SCALARS. No new array-layer or engine-invariant violation was found.

## Non-blocking evidence status

Replacement results, fresh integration evidence covering `foundation`, and prerequisite re-verification remain pending as scheduled. Historical CUDA 13.3 results cannot establish the revised claims.

Reviewed the committed changes, messages, brief, code, tests and records without building or running CTest.

VERDICT: return
