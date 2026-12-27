SUBJECT: 9551fb5c06e5e6e8edd98de8295c8528b382f4766cabca6a3a36cd0f2606bc35

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| A1 — Optional FFTW and cuFFT providers | Fixed | Both providers are implemented, declared, selectable and covered by independent parity tests. |
| 1 — Mixed C++/CUDA linkage | Fixed | Distinct inline namespaces and the mixed executable remain intact. |
| 2 — Imaginary DC and Nyquist contributions | Fixed | Hermitian projection and independent regressions remain intact. |
| 3 — Multidimensional inverse-real cancellation | Fixed | Conjugate-partner projection precedes provider dispatch. |
| 4 — Tolerance discrepancies | Fixed | Rounding and composition allowances remain intact. |
| 5 — Layout and aliasing references | Fixed | Independent defining sums and equality comparisons remain intact. |
| 6 — Refusal preservation and empty arrays | Fixed | Existing transform refusal and empty-array checks remain intact. |
| Bluestein normalization | Fixed | Scaling still precedes the inverse transform. |
| Empty `ParallelFor` view lists | Open | Unchanged and non-blocking. |
| Algorithm, scope and layer observations | Fixed | Provider code remains within `foundation`. |
| Passing evidence | Open | The claim remains proposed with no cited results. Non-blocking for this review. |
| 7 — Hermitian projection underflow | Withdrawn | The documented numerical domain and intermediate-underflow rule exclude the counterexample. |
| 8 — Deleted exact invariance test | Fixed | The paired inputs and numerical equality assertion remain intact. |
| 9 — Mixed-translation-unit reference independence | Fixed | Independent long-double defining sums remain intact. |
| Mixed-test Stockham lengths | Fixed | The calculated lengths remain 256, 60 and 256. |
| Stale inverse-reference comment | Fixed | The comment correctly describes the rounded half-spectrum. |
| 10 — Equality assertion weaker than bitwise claim | Fixed | Numerical equality and elementwise bit representation equality remain asserted. |

**New blocking findings**

| Finding | State |
|---|---|
| 11 — Provider counters include failed transforms | Open |
| 12 — Selection-preservation tests miss resets to defaults | Open |

## Blocking findings

### 11 — Provider counters include failed transforms

`foundation/fft/src/fft_provider.cc:49–59` increments each counter before invoking the provider. This contradicts the completed-transform count documented in `foundation/fft/include/imce/foundation/fft/fft_provider.h:109–120` and claimed in `research/claims/CLM-FFT-TRANSFORMS.yaml:66–67`.

**Failing scenario.** Select cuFFT and submit a valid transform for which the work array allocation succeeds but cuFFT cannot allocate its planning workspace. `cufftMakePlanMany64` fails at `foundation/fft/src/fft_cufft.cc:93–95`, and the execution loop never runs. The counter nevertheless increases by one. An FFTW planning failure has the same defect. A concurrent observer can also see a transform counted before execution begins.

**Fix.** Increment the counter only after the provider reports successful completion. Define the counting semantics for partial failures explicitly and add a deterministic failure-path regression that verifies the counter remains unchanged when planning fails.

### 12 — Selection-preservation tests miss resets to defaults

`foundation/fft/tests/fft_provider_test.cc:122–163` does not adequately establish the claim at `research/claims/CLM-FFT-TRANSFORMS.yaml:62–65` that each refused selection preserves the selection.

The fixture restores both defaults after each test. The invalid-enumerator and incompatible-provider tests consequently begin with the defaults selected. The unavailable-provider test explicitly selects IMCE, which is already the default for a space without its optional provider.

**Failing scenario.** In the FFTW-plus-cuFFT build, explicitly select IMCE for the host, then request cuFFT for the host. An implementation that returns `kInvalidArgument` but resets the host selection to FFTW violates the claim and passes the current refusal tests. Indeed, resetting both spaces to their defaults on every refusal would pass the entire current selection test suite.

The incompatible-provider test also performs two refused calls before checking either selection, allowing a subsequent call to conceal a mutation.

**Fix.** Exercise refusals from non-default selections wherever available. Snapshot both spaces and assert both selections immediately after each rejected call. Include an unavailable-provider refusal while the other space has a non-default selection in the FFTW-only build.

## Other verification

- **Provider integration.** Both options default to OFF. The dependency entries identify CTX-F-FFT as their consumer. FFTW configuration emits the GPL warning, and cuFFT requires the CUDA runtime build. Vendor headers and calls remain within `foundation`.
- **Parity and references.** The new tests cover both precisions, both Fourier directions, real and inverse-real transforms, all eight trigonometric kinds and the claimed multidimensional cases. They independently evaluate defining sums and compare both implementations against those sums and against each other. The extracted trigonometric reference formulas are unchanged.
- **Test preservation.** No existing assertion or tolerance was weakened. The mixed-translation-unit and bitwise invariance regressions remain present.
- **Scope and records.** The node-specific changes are confined to its FFT output, interface, permitted dependency entries and research records. The remaining incremental history comes from the merged main branch. The preserved review report's SHA-256 matches `EVD-FFT-REVIEW-4`, including the previous subject, commit and failing verdict.

## Non-blocking observations

- The existing empty `ParallelFor` view lists remain, with separate operand checks.
- `research/claims/CLM-FFT-TRANSFORMS.yaml:86–90` remains proposed with an empty evidence list. Passing native, provider, device and foundation integration evidence remains outstanding. The reported local passes were not independently certified.

I reviewed the committed incremental diff, commit history, generated brief, implementation, tests and records without building the project or running ctest. The previous provider omission is resolved. Findings 11 and 12 require another repair round.

VERDICT: return
