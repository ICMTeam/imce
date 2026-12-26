SUBJECT: b79503ddd8b2eb313da87a4f8e9b800e91b812273b0651cdeacefac76794d43b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1. MidpointMoment intermediate overflow | Fixed | The scaled reduction and regression at `transport_test.cc:996–1009` address the original counterexample. See N1 below for a different overflow case. |
| F2. Density intermediate overflow | Fixed | The scaled accumulator and cancellation regression at `transport_test.cc:1014–1030` address the original counterexample. See N2 below. |
| F3. NaNs discarded by maximum calculations | Fixed | Both comparisons now explicitly check finiteness at `transport_test.cc:282–285,454–458`. |
| F4. Masked empty-weight refusal | Fixed | `transport_test.cc:816–820` isolates zero directions with empty intensities and nonzero output sentinels. |
| F5. Device refusal tests and missing weight checks | Fixed | `transport_test.cc:632–658` uses buffers in the requested space and fetches all three buffers through the fenced helper. The CPU-only probes remain separate. |
| F6. First device allocation failure | Fixed | `transport_test.cc:484–491` directly checks the allocation and independently checks the D1 failure. The revised claim matches these checks. |
| F7. JSON schemes type | Fixed | `CMakeLists.txt:125–129` requires an array of exactly two entries before indexing. |
| Provider-error write guarantee | Fixed | `transport.h:204–212,263–269` qualifies the guarantee and documents possible post-launch errors. |
| Parity tolerance explanation | Fixed | `parity-transport.json:31` now states seven orders of magnitude. |

## New blocking findings

### N1. MidpointMoment can return infinity for an exactly zero moment

`kernels/phase_space/include/imce/kernels/phase_space/transport.h:43–52,186–189,334–349`  
`research/claims/CLM-PHASE-SPACE-TRANSPORT.yaml:37–41`

On the host, take eight cells, \(L=2^{127}\), every density equal to \(2^{500}\), and test values in this order:

\[
[2^{400},-2^{399},-2^{399},2^{500},-2^{500},0,0,0].
\]

Every input is inside the numeric domain. The exact moment is zero. The original sequential reduction also cancels these terms exactly.

The new grouping produces the following binary64 calculation.

- The small sum is \(-2^{900}\).
- The scaled large sum adds \(2^{800},2^{900},-2^{900}\) in order. The first contribution is lost to rounding, leaving zero.
- `Combine` takes its `large == 0.0` branch and evaluates \(2^{124}(-2^{900})=-2^{1024}\), returning negative infinity.

The host reduction order is explicit in `foundation/runtime/include/imce/foundation/runtime/parallel.h:280–285`. This is a representable-result overflow introduced by the grouping change. The header's overflow guarantee and the proposed claim are false for this case.

**Fix.** Preserve cancellation information when combining terms, for example through a sufficiently accurate accumulator or an overflow-triggered fallback that recomputes the sum with sufficient precision before applying the length factor. Add this exact-zero regression in both execution spaces.

### N2. Density can overflow even when the exact density is below the largest double

`kernels/phase_space/include/imce/kernels/phase_space/transport.h:43–52,189,291–298`  
`research/claims/CLM-PHASE-SPACE-TRANSPORT.yaml:37–41`

Take one cell and \(2^{24}+8\) directions. Every weight is \(2^{500}\). The first \(2^{24}\) intensities are \(2^{500}\), followed by eight intensities of \(-2^{469}\).

The exact density is

\[
2^{1024}-8\cdot2^{969}
=2^{1024}-2^{972},
\]

which is representable and below the largest finite double.

The scaled accumulator reaches \(2^{924}\) exactly. Each subsequent subtraction is \(2^{869}\), one quarter of the spacing immediately below \(2^{924}\), so every subtraction rounds back to \(2^{924}\). `Combine` then multiplies by \(2^{100}\) and returns positive infinity.

The original cancellation regression uses exactly representable additions throughout the scaled accumulation. It cannot detect this failure.

**Fix.** Retain the contributions lost during accumulation sufficiently to determine the finite result before unscaling. Add a regression with these inputs and the independently derived finite expected value. The same robust accumulation strategy may address N1 and N2.

## Non-blocking observations

No additional non-blocking findings.

## Review coverage

I reviewed the committed diff `5502a36b808e..e2d13bedf60a`, both commit messages, the generated brief, the revised claim, the relevant runtime interfaces and the previous review record. The previous report's SHA-256 matches its evidence record.

The changes stay within the declared outputs and the node's research records. The D1 reference comparisons, observed-order bands and parity tolerances remain intact. The refusal-test changes preserve the relevant coverage using valid buffers where execution is available. I found no new layer or engine-invariant violation.

The claim remains proposed, with the current test and device evidence pending at the reviewed commit. I did not build the project or run tests. Both new counterexamples follow from the committed host arithmetic.

VERDICT: return
