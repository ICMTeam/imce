SUBJECT: 4a690601c6ac440794a1ac066325f330e8a52aa3de6a9f648a4980019528df64

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The scratch directory is inside the existing fixture exclusion. |
| 2. UBSan and coverage flags rejected | Fixed | The replacement compile and link flags match the unchanged allowlist. |
| 3. Component build type omitted | Fixed | Every component configure receives `CMAKE_BUILD_TYPE`. |
| 4. Incomplete provider coverage | Fixed | All seven providers are requested and distinguished from unknown components. |
| 5. Insufficient preset verification | Open | The independent table and separate listings address the original omissions, but the comparison still accepts incorrect CUDA settings. |
| 6. False-valued component names | Fixed | Explicit list lengths preserve both diagnostics, with regression cases for `OFF` and `x-NOTFOUND`. |
| Non-blocking CMake version attribution | Open | The module and interface are corrected, but the installation claim retains the old assertion. |
| Opt-in route, CUDA deferral and baselines | Fixed | Previously satisfactory and unchanged in substance. |
| Ownership and outstanding evidence | Open | Ownership remains sound. Passing results and integration evidence remain due before glue. |

## Blocking findings

1. **The preset comparison can accept a missing CUDA provider.** `tests/package/package_test.cmake:395–407,458–461` converts JSON members into a semicolon-separated CMake list. Remove `IMCE_WITH_CUFFT` from the CUDA cache object and change the `IMCE_WITH_CUBLAS` value to `"ON;IMCE_WITH_CUFFT=ON"`. The resulting list sorts identically to the expected four assignments, although the JSON contains only three variables. Listing the preset does not detect this, and CUDA configuration is deferred. This contradicts the exact cache-variable comparison claimed in `research/claims/CLM-PACKAGE-PRESETS.yaml:26–29`. Compare the JSON object’s member count and each independently expected key and value directly, preserving string boundaries. Apply the same approach to the other object comparisons.

2. **The all-layers request does not verify the claimed provider results.** `tests/package/package_test.cmake:263` matches only `${_found}`, whereas `research/claims/CLM-PACKAGE-INSTALL.yaml:30` says the no-components and all-four-layers requests both demonstrate every provider absent. A regression setting `IMCE_cuda_FOUND` true only when all four layers are requested would pass all 22 cases. Require `${_found} ${_none}` for the all-layers request too.

## Non-blocking findings

- `research/claims/CLM-PACKAGE-INSTALL.yaml:12–14` still says the project-specific include variable needs CMake 3.15 while also saying it was documented in 3.12. Remove the obsolete 3.15 assertion. The repository’s 3.25 minimum makes this immaterial to the recorded environment.
- The incremental diff stays within the declared outputs and node records. The existing layering checker is unchanged. The previous review record matches its stored report digest.
- Both claims remain proposed. Remote passing results and a fresh integration result covering `cmake` remain due before glue. The unrecorded trials do not discharge those requirements.

Reviewed commits `317b0b62bc0d` and `e33684b29c46` against `40c2ffeb56fb` by inspection. The generated brief matches the requested review subject. No project build or CTest execution was performed.

VERDICT: return
