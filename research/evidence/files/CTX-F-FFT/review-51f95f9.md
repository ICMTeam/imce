SUBJECT: 6d7606de5b907483d1d35d6e786e08e9d5b3464e19d1197359b1b84b9cc9f7bf

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| A1 — Optional FFTW and cuFFT providers | Open | Neither provider is implemented or tested. |
| 1 — Mixed C++/CUDA linkage | Fixed | The compiler-dependent implementation and public routines now occupy distinct inline namespaces. The mixed executable exercises both compilation paths. |
| 2 — Imaginary DC and Nyquist contributions | Fixed | The projection removes these components before transformation. The new tests cover both frequencies independently at lengths 10 and 74. |
| 3 — Multidimensional inverse-real cancellation | Fixed | The conjugate-partner projection addresses the reported cancellation. Independent arbitrary-spectrum references and the original regression are present. |
| 4 — Tolerance discrepancies | Fixed | The claim states the rounding and composition allowances. The inverse reference uses the rounded half-spectrum directly. |
| 5 — Layout and aliasing references | Fixed | Both baselines now have independent defining-sum checks, with the original equality comparisons retained. |
| 6 — Refusal preservation and empty arrays | Fixed | The applicable refusal classes and immediate sentinel checks are present, including trigonometric overflow and empty-array coverage. |
| Bluestein normalization | Fixed | The normalization precedes the inverse transform. |
| Empty `ParallelFor` view lists | Open | Non-blocking, as in review 1. |
| Algorithm, scope and layer observations | Fixed | No regression identified in the previously reviewed algorithms, ownership boundaries or engine invariants. |
| Passing evidence | Open | The claim remains proposed with no cited evidence. |

## Outstanding blocking item

**A1 — Optional providers remain outstanding.** `research/contexts/CTX-F-FFT.yaml:17–18` requires FFTW and cuFFT. `research/interfaces/fft.json:39` still declares an empty provider list. A caller cannot select either provider. Following the pending lead decision, implement both providers, their dependency records, selection and independent parity tests under ADR 0016.

## New blocking findings

Paths below are relative to `foundation/fft/` unless otherwise indicated.

### 7. The Hermitian projection can lose an entire representable real result

`include/imce/foundation/fft/fft.h:49–57,432–436` promises accuracy relative to the exact transform on the documented domain of complex element magnitudes.

For a float transform of shape `(1,4)`, let δ be `2^-149`, the smallest positive float, and supply the half-spectrum

`[0, δ + i, 0, i]`.

Both nonzero complex elements have magnitude approximately 1, within the documented domain. The exact real backward transform is `[δ, 0, -δ, 0]`, entirely representable in float.

At frequencies 1 and 3, the projection computes δ/2 in float. Both values round to zero under round-to-nearest-even. The resulting transform is identically zero, with relative error 1.

Preserve the small Hermitian component through projection and transformation, for example by scaling the projected spectrum before halving and undoing the scaling after transformation with appropriate range protection. Add the exact regression above. Alternatively, obtain an explicit domain decision if the intended restriction applies separately to each real and imaginary component.

### 8. The previous exact invariance test was deleted

`tests/fft_test.cc:352–415` replaces the test at `3c1711767e4a:foundation/fft/tests/fft_test.cc:335–362`. The former test required exact equality between transforms of the same length-10 spectrum with and without imaginary DC and Nyquist components.

The replacement checks independent numerical accuracy within tolerance. An implementation that introduces a one-ULP difference when those imaginary components are present can pass the replacement checks while failing the former equality assertion. The large cancellation regressions exercise a valuable additional property but do not preserve that assertion.

Restore the original paired-input equality check alongside the new defining-sum and cancellation tests. This also preserves compliance with `docs/OS.md:494–495`.

### 9. The mixed-translation-unit numerical baseline is not independent

`tests/cuda/fft_mixed.cu:89–125` obtains every expected numerical result from production routines in `tests/fft_mixed_host.cc:46–71`. Neither compilation path is independently checked on these inputs.

For example, a shared defect that doubles every length-60 `RealFft` output gives identical nonzero host and device results and zero measured distance. Length 60 is absent from the independent real-transform cases at `tests/fft_test.cc:327–335`. The mixed test passes despite the incorrect transform.

Retain the host/device comparison and refusal checks. Validate the host baselines against independent long-double defining sums for the same complex, real and DCT-II inputs, as was done for finding 5. This satisfies the independent-reference rule in `docs/OS.md:491–493`.

## Non-blocking observations

- `tests/cuda/fft_mixed.cu:116–125` uses incorrect Stockham lengths for two tolerances. Length 74 requires 256, since `2·74−1 = 147`. The claimed trigonometric tolerance for length 60 uses the Stockham length for 122, also 256 because 61 is prime. Both implemented thresholds are stricter than the claim. Use the shared tolerance calculation to prevent drift.
- `include/imce/foundation/fft/fft.h:422,450` and `trig_transform.h:346,356` still pass empty view lists despite the contract in `foundation/runtime/include/imce/foundation/runtime/parallel.h:179–189`. The existing operand checks provide separate protection.
- `tests/fft_test.cc:279–280` still describes the former inverse reference. Update the comment to describe the defining sum of the rounded spectrum.
- The incremental diff consists of one implementation commit and stays within the module and its research records. The previous failed review is preserved, and its report digest matches the evidence record. I found no upward dependency or engine-invariant violation.
- `research/claims/CLM-FFT-TRANSFORMS.yaml:61–65` remains proposed with an empty evidence list. Passing test, device and `foundation` integration evidence remain outstanding. I reviewed the committed diff, code, tests and records without building the project or running ctest. The reported local results were not independently certified.

VERDICT: return
