SUBJECT: c1a0931b0babf7951b47e0d4640a70136f7fbc76d3317c8fa23d7dcf4ed83a46

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Stale sparse transpose | Fixed | Independent CSR copies and caller-mutation regression remain intact. |
| 2. Failed diagonal probe | Fixed | Staged probing preserves the output and propagates the failure status. |
| 3. Output aliasing | Fixed | Recursive storage-overlap checks remain intact. |
| 4. Late nested scalar refusal | Fixed | Recursive validation precedes execution. |
| 5. In-domain backward stability | Withdrawn | The binding decision of 2026-12-27 excludes the intermediate-overflow counterexample. |
| 6. Misaligned block diagonal | Fixed | Whole-operator probing and the identity regression remain intact. |
| 7. Host/device numerical inputs | Fixed | Generator initialization remains inside each memory-space loop. |
| 8. Refusal coverage | Fixed | Existing refusal regressions remain intact. |
| 9. Product validation rejects a valid orientation | Fixed | Validation follows factor order and scaling in both orientations. |
| 10. Failed probing through composites | Fixed | Sum and aligned-block diagonals remain staged. |
| 11. Missing public methods | Fixed | Interface inventory and mutation checks remain intact. |
| 12. Recursive scale validation rejects skipped operands | Fixed | Zero-scale and empty-extent shortcuts and their regressions remain intact. |
| 13. Overbroad diagonal failure guarantee | Fixed | The interface continues to distinguish callback and probing failures from other failures. |
| 14. Composite failure status insufficiently checked | Fixed | Direct and composite regressions retain code, message and output checks. |
| 15. CUDA coverage includes an excluded documentation check | Open | The revised claim still attributes the Doxygen check to both CUDA configurations. |

## New blocking finding

### F15 — The CUDA claim includes a test neither CUDA command runs

**Location:** `research/claims/CLM-LINOP-OPERATORS.yaml:84–92`, particularly lines 85–89. Test registration is at `kernels/algebra/operator/CMakeLists.txt:113–120`.

The claim names the no-exceptions and Doxygen checks immediately before asserting that “These pass” in the CPU configurations **and** in the CUDA presets. The new parenthetical correctly describes the CUDA label selection, but leaves that broader assertion in place.

**Failing scenario:** Both CUDA commands succeed in both configurations. The operator documentation test carries `kernels;docs`, so the toolkit exclusion `-LE '^(once|docs|gpu)$'` removes it. The device inclusion `-L '^gpu$'` also removes it. Neither record establishes that the documentation check passed in either CUDA configuration.

**Fix:** End the CPU coverage sentence before introducing CUDA coverage. State separately that the toolkit runs cover the build and tests carrying none of the three excluded labels, and that the device runs cover the GPU-labelled numerical and refusal tests compiled by nvcc. Attribute Doxygen coverage to the CPU runs alone. No command or test change is necessary.

## Verification

- The generated brief matches the requested review subject and HEAD.
- The committed comparison from `92cb9ce3f504` through `cf98ac20ed47` contains no changes to `kernels/algebra/operator`, `research/interfaces/operator.json` or the LINOP acceptance specification. The intervening history includes the original integration, evidence and glue records, the layer-end reopening and the scope H wording commits.
- Acceptance A1 retains independent integer references for all four underlying operator types and four compositions, with transpose application and diagonal extraction on host and device. No operator test was weakened.
- `CMakePresets.json` and `cmake/presets/base.json` establish both CUDA configurations, `IMCE_RUNTIME_CUDA=ON`, architecture 86 and CUDA host compiler `g++-14`. `cmake/toolchain.json` pins nvcc 12.9.86 and `g++-14` 14.3.0.
- `tools/imce_os/remote.py:533–589` supports the recorded GPU identity, toolkit-only visibility restriction and toolchain identification.
- `kernels/algebra/operator/CMakeLists.txt:63–83` establishes nvcc compilation and GPU labels for both registrations of each numerical and refusal test. The corrected build-directory CTest commands select those registrations as intended.
- The previous review record names the reviewed commit and subject. Its recorded SHA-256 matches the committed report.
- No new layer, vendor-boundary or engine-invariant violation was found.

## Non-blocking observations

The two comment inaccuracies identified in the previous review remain unchanged. Neither affects the assertions.

Replacement CPU and CUDA evidence remains pending, as expected for this wording review. I did not build the project or run CTest.

VERDICT: return
