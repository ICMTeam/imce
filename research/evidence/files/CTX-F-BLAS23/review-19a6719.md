SUBJECT: 3f68c167580bb47354552dc4112e59241c37393f1d7c2535157abe22e33b87e2

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Provider parity inputs | Fixed | All 16 generators restart with the same seed inside the path loop. |
| 2. Empty matrices | Fixed | `MatrixOf` normalizes unused leading dimensions. The new test exercises ordinary empty arrays on every path. |
| 3. Storage-size overflow | Fixed | Band validation uses safe comparisons and `PackedSizeIs` checks multiplication before evaluating it. Boundary cases are present. |
| 4. Zero-alpha non-reading | Fixed | The exact tests poison ignored inputs, including both triangular operands. Dispatch avoids cuBLAS for zero alpha. |
| 5. Missing x comparison | Fixed | `CheckSymmetricMv` compares the complete stored x image. |
| 6. Dangling captures | Fixed | `kOne` has static storage duration. |
| 7. Ambiguous shape tests | Fixed | The two previously identified GEMV and GEMM cases now isolate their intended failures. The expanded claim introduces a separate issue below. |
| 8. Hermitian diagonal semantics | Fixed | Accessors return references and rank-k diagonal scaling uses real arithmetic. The revised claim excludes nonfinite data. |
| 9. Device coverage description | Fixed | The claim distinguishes right-side work distribution and numerical tests from refusal tests. |
| Record blocker | Open, outside this verdict | Both prerequisite nodes have been reopened. Their fresh results and reviews remain pending and must precede BLAS23 glue. |
| cuBLAS handle retention | Open, non-blocking | The thread-local handle lifetime is unchanged. |
| Parity padding comparison | Fixed | `ExpectMatrixNear` visits every stored row through `ld`. |

## New blocking findings

Paths below are relative to `foundation/linalg/blas23/` unless otherwise indicated.

### 1. The empty-matrix test masks an incorrect default provider

`tests/blas23_checks_test.cc:422,436–439,534–543`

The new `Shapes` test explicitly selects the expected default before `Providers.TheSelectionFollowsTheBuild` checks it. Both tests run in the same executable, with `Shapes` registered first.

In a cuBLAS-enabled build, changing the initial provider to `kImce` would now leave the default-provider assertion passing. The empty-matrix test has already overwritten the incorrect initial state. This weakens an existing check of `CLM-BLAS23-DEVICE` and ADR 0016 rule 4.

**Fix:** Save the actual selection before iterating through paths and restore that saved value afterward, including on early test failure. Alternatively, test the initial selection in a separate process.

### 2. The revised claim promises single-extent failures that the fixtures do not isolate

`research/claims/CLM-BLAS23-ROUTINES.yaml:30–31`; `tests/blas23_checks_test.cc:348–356,369,373,378,382–386,388–392`

The new statement says each shape case disagrees in one extent only. Several cases still substitute a `2 × 4` or `4 × 2` matrix where `3 × 3` is required.

For example, `Gemm C` supplies a `2 × 4` output for two `3 × 3` inputs. Removing either the output-row check or the output-column check in `blas3.h:169–171` leaves the test passing. `Hemm B` similarly disagrees in both dimensions.

**Fix:** Use `2 × 3` and `3 × 2` fixtures to isolate the relevant dimensions, retaining separate row and column refusal cases where both are claimed. Apply this to the other affected matrix fixtures, or narrow the statement to the isolation actually demonstrated.

### 3. The claimed Hermitian NaN sentinels are finite

`research/claims/CLM-BLAS23-ROUTINES.yaml:24–27`; `tests/blas23_cases.h:123–132`; `tests/blas2_test.cc:578–582`; `tests/blas3_test.cc:279–283`

The revised claim expressly includes imaginary parts of Hermitian diagonals among the NaN sentinels. The exact fixtures set these components to `7`.

For example, a HERK implementation that scales a complex diagonal before extracting its real part can propagate an ignored NaN through multiplication by zero while passing the finite-sentinel cases. The new implementation avoids that operation, but the stated regression coverage is absent.

**Fix:** Add imaginary-only NaN cases with finite real components, preserving the original image on early returns and independently expecting zero imaginary components on writes. Alternatively, accurately describe the finite sentinel and limit the claim to what it demonstrates.

### 4. The device claim attributes a vendor observation to tests that bypass the vendor

`research/claims/CLM-BLAS23-DEVICE.yaml:18–20`; `include/imce/foundation/linalg/blas2.h:182,351`; `include/imce/foundation/linalg/blas3.h:182,249,445,510`

The claim says the tests showed that cuBLAS reads ignored zero-alpha inputs. The committed tests exercise the public interface, which now bypasses cuBLAS for those calls. The same tests would pass if the vendor implementation instead left every such input unread. No committed result in this subject establishes the asserted vendor observation.

**Fix:** Describe the fallback as protecting against possible vendor reads, consistent with the `UseCublas` documentation. If retaining the stronger empirical assertion, provide independent recorded evidence that exercises the affected vendor calls directly.

## Non-blocking findings

- `src/blas23_cublas.cc:94–105` retains a cuBLAS handle for each thread without destroying it. Repeated short-lived worker threads can accumulate resources.
- `tests/blas23_parity_test.cc:247` checks complex padding through `isnan(abs(value))`. A write replacing one NaN component with a finite value can escape this check. The exact tests already have a component-wise `Same` helper suitable for this purpose.

## Review scope

I reviewed the committed incremental diff from `4589ee9cd7d4` through `19a671960b69`, both commit messages, the generated brief, the revised claims and the previous review record. The previous report's recorded source digest matches its file.

The numerical reference definitions remain independent. The incremental implementation changes respect the foundation layer and output boundaries. The prerequisite lifecycle changes are consistent with the announced re-verification. Their outstanding evidence and the forthcoming BLAS23 execution round are outside this incremental verdict.

I did not build the project or run tests.

VERDICT: return
