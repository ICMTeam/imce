SUBJECT: 785996886a0a1ea29c9da41534178cf358b9b22fb07df00884ac8948f9fe7e93

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| A1 — Optional FFTW and cuFFT providers | Open | Neither provider is implemented or tested. |
| 1 — Mixed C++/CUDA linkage | Fixed | The distinct inline namespaces and mixed executable remain intact. |
| 2 — Imaginary DC and Nyquist contributions | Fixed | The projection and independent frequency regressions remain intact. |
| 3 — Multidimensional inverse-real cancellation | Fixed | The conjugate-partner projection and cancellation regression remain intact. |
| 4 — Tolerance discrepancies | Fixed | The claim describes the rounding and composition allowances. |
| 5 — Layout and aliasing references | Fixed | Independent defining-sum checks and equality comparisons remain intact. |
| 6 — Refusal preservation and empty arrays | Fixed | The previously reviewed refusal and preservation checks remain intact. |
| Bluestein normalization | Fixed | Normalization still precedes the inverse transform. |
| Empty `ParallelFor` view lists | Open | Non-blocking, as in previous reviews. |
| Algorithm, scope and layer observations | Fixed | No regression identified. |
| Passing evidence | Open | The claim remains proposed with no cited evidence. |
| 7 — Hermitian projection underflow | Withdrawn | The documented per-component domain excludes the counterexample under the applicable numerical-domain rule. |
| 8 — Deleted exact invariance test | Fixed | The original paired inputs and exact numerical equality assertion are restored. The new bitwise claim has a separate issue below. |
| 9 — Mixed-translation-unit reference independence | Fixed | Independent long-double defining sums now check all three host baselines. |
| Mixed-test Stockham lengths | Fixed | The calculated lengths are 256, 60 and 256. |
| Stale inverse-reference comment | Fixed | The comment now describes the rounded half-spectrum reference correctly. |

## Outstanding blocking item

### A1 — Optional providers remain outstanding

`research/contexts/CTX-F-FFT.yaml:17–18` requires optional FFTW and cuFFT providers. `research/interfaces/fft.json:39` still declares an empty provider list, and `foundation/fft/CMakeLists.txt:3–8` describes an implementation without vendor libraries.

**Failing scenario.** A caller seeking an FFTW host transform or cuFFT device transform cannot enable or select either provider. Neither provider has parity coverage.

**Fix.** Following the pending lead decision, implement both providers, dependency records, selection and independent-reference parity tests under `docs/decisions/0016-numerical-providers.md:56–90`.

## New blocking finding

### 10. The restored equality assertion is weaker than the new bitwise claim

`research/claims/CLM-FFT-TRANSFORMS.yaml:39–40` explicitly claims that the paired transforms give the same bits. `foundation/fft/tests/fft_test.cc:380–399` compares `std::vector<R>` using `EXPECT_EQ`, which performs floating-point value equality.

**Failing scenario.** If the two output vectors contain `+0.0` and `-0.0` respectively at a corresponding position, the assertion passes despite the different representations. The same applies if a regression produces corresponding signed zeros in both otherwise identical vectors. The test does not establish the stated bitwise property.

**Fix.** Compare corresponding elements using `std::bit_cast` to equal-width unsigned integers, retaining the existing numerical comparison. Alternatively, describe the tested property as exact numerical equality in both the claim and test comment. That preserves the original assertion without overstating it.

## Non-blocking observations

- **Numerical domain.** `foundation/fft/include/imce/foundation/fft/fft.h:54–59` explicitly applies the limits to individual real and imaginary components. I accept this interpretation of `docs/OS.md:535–546` for this node, activated on 2026-12-26. The previous `2^-149` counterexample remains a limitation outside that domain. No arithmetic change was made.
- **Mixed-test tolerances.** `foundation/fft/tests/cuda/fft_mixed.cu:130–147,194–209` now computes the correct thresholds. It duplicates the formula in `fft_test_support.h:193–213`. Sharing the implementation would reduce future drift. The two increased thresholds correct the previously identified length errors and agree with the claim.
- **Runtime view contract.** `foundation/fft/include/imce/foundation/fft/fft.h:424,452` and `trig_transform.h:346,356` still supply empty view lists. Separate operand checks continue to provide protection.
- **Scope and records.** The incremental range contains one implementation commit and seven changed files, all within the module or its research records. The preserved review report's SHA-256 matches `EVD-FFT-REVIEW-2`. I found no upward dependency or engine-invariant regression.
- **Evidence.** `research/claims/CLM-FFT-TRANSFORMS.yaml:64–68` remains proposed with an empty evidence list. Passing test, device and foundation integration evidence remain outstanding. I reviewed the committed diff, log, brief, code, tests and records without building or running ctest. The reported local passes were not independently certified.

VERDICT: return
