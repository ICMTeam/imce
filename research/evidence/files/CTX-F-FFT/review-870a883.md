SUBJECT: 97b76735945d181a813c70a51299212003ad4fdcc3f44f262b7ebabbffeee594

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| A1 — Optional FFTW and cuFFT providers | Open | Neither provider is implemented or tested. Blocking. |
| 1 — Mixed C++/CUDA linkage | Fixed | Distinct inline namespaces and the mixed executable remain intact. |
| 2 — Imaginary DC and Nyquist contributions | Fixed | Projection and independent frequency regressions remain intact. |
| 3 — Multidimensional inverse-real cancellation | Fixed | Conjugate-partner projection and cancellation regression remain intact. |
| 4 — Tolerance discrepancies | Fixed | The claim retains the rounding and composition allowances. |
| 5 — Layout and aliasing references | Fixed | Independent defining sums and equality comparisons remain intact. |
| 6 — Refusal preservation and empty arrays | Fixed | Existing refusal, preservation and empty-array checks remain intact. |
| Bluestein normalization | Fixed | Scaling still precedes the inverse transform. |
| Empty `ParallelFor` view lists | Open | Unchanged and non-blocking. |
| Algorithm, scope and layer observations | Fixed | No regression identified. |
| Passing evidence | Open | The claim remains proposed with no cited evidence. Non-blocking for this review. |
| 7 — Hermitian projection underflow | Withdrawn | The documented component-wise numerical domain excludes the counterexample. |
| 8 — Deleted exact invariance test | Fixed | The original paired inputs and numerical equality assertion are preserved. |
| 9 — Mixed-translation-unit reference independence | Fixed | Independent long-double defining sums continue to check all three host baselines. |
| Mixed-test Stockham lengths | Fixed | The calculated lengths remain 256, 60 and 256. |
| Stale inverse-reference comment | Fixed | The comment correctly describes the rounded half-spectrum reference. |
| 10 — Equality assertion weaker than bitwise claim | Fixed | Both numerical equality and equality of every element's bit representation are now asserted. |

**New findings:** None.

## Outstanding blocking item

### A1 — Optional FFTW and cuFFT providers remain outstanding

`research/contexts/CTX-F-FFT.yaml:17–18` requires both optional providers. `research/interfaces/fft.json:39` declares an empty provider list, and `foundation/fft/CMakeLists.txt:3–8` confirms that the implementation calls no vendor library.

**Failing scenario.** A caller seeking an FFTW host transform or a cuFFT device transform cannot enable or select either provider. Neither provider has parity coverage.

**Fix.** Following the pending lead decision on dependency records, implement both providers under `docs/decisions/0016-numerical-providers.md:56–90`, including dependency declarations, default-off build options, explicit selection, provider reporting and parity tests against independent references. Record evidence for both provider and native paths.

## Verification of finding 10

`foundation/fft/tests/fft_test.cc:381–413` now converts every output element using `std::bit_cast` to `std::uint32_t` or `std::uint64_t`, matching the two tested floating-point types in the stated environments.

The test retains `EXPECT_EQ(plain, other)` and adds `EXPECT_EQ(Bits(plain), Bits(other))`. A corresponding pair of positive and negative zeros now fails the second assertion. The original length-10 inputs, both precisions and the iteration over available memory spaces are preserved. This establishes the property stated in `research/claims/CLM-FFT-TRANSFORMS.yaml:39–40` for the specified cases.

No existing test was weakened.

## Non-blocking observations

- **Runtime view contract.** `foundation/fft/include/imce/foundation/fft/fft.h:424,452` and `trig_transform.h:346,356` continue to pass empty view lists. Separate operand checks remain in place.
- **Scope and records.** The incremental range contains one commit and four changed files, confined to the FFT test and its research records. The preserved review report's SHA-256 matches `EVD-FFT-REVIEW-3`, which records the previous subject, commit and failing verdict correctly. No production code, layer dependency or engine invariant changed.
- **Evidence.** `research/claims/CLM-FFT-TRANSFORMS.yaml:64–68` remains proposed with an empty evidence list. Passing test, device and foundation integration evidence remain outstanding. I reviewed the committed diff, log, brief, code, tests and records without building or running ctest. The reported local passes were not independently certified.

The incremental repair resolves finding 10. The outstanding provider requirement is the sole blocking finding.

VERDICT: return
