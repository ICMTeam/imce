SUBJECT: 25232a0fdfccbc16ecb1e64e40a6f7cc09c15336269290c348c11aae144bc65c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths below are relative to `foundation/linalg/blas23/` unless otherwise indicated.

1. **Provider parity uses different inputs.** `tests/blas23_parity_test.cc:295,357,438,524,582`, `tests/blas2_test.cc:169,188,291,429,496,597`, `tests/blas3_test.cc:147,208,324,352,478`. Every `Draw` is constructed outside the path loop. For example, the cuBLAS GEMM cases receive different matrices and scalars from the IMCE cases. Each can meet its own reference bound without establishing the claimed agreement within twice that bound. The exact tests have the same problem. Reset each generator to the same seed inside the path loop or generate each case once and replay it on every path. ADR 0016 rule 3 requires identical inputs.

2. **Valid empty matrices are refused.** `include/imce/foundation/linalg/blas23_internal.h:155–159`. A default `LayoutLeft` array of shape `(0,3)` has strides `(1,0)`. `MatrixOf` requires a leading dimension of at least one and returns `kInvalidArgument`. Consequently, GEMV cannot take its documented empty-input return, and GEMM with `(3,0) × (0,2)` cannot scale its output. `tests/blas23_test_support.h:270–274` masks this with artificial padding. Normalize unused leading dimensions for empty matrices and test ordinary `CreateArray` views on every path.

3. **Storage-size validation can overflow.** `include/imce/foundation/linalg/blas2.h:170,235` and `blas23_internal.h:193`. A one-element band matrix with `kl = INT64_MAX` and `ku = 1` overflows the signed expression `kl + ku + 1` before the promised shape refusal. `k + 1` has the same defect, and `n * (n + 1)` overflows for `n = 3037000500`. Invalid storage can consequently reach indexing with undefined behavior. Use checked arithmetic or subtraction-based comparisons, divide the even packed-size factor first, and add boundary refusal cases.

4. **The zero-alpha tests do not establish non-reading.** `tests/blas2_test.cc:132–152,263–277,466–474,553–564` and `tests/blas3_test.cc:125–134,175–184,269–286,454–463`. Referenced input entries remain finite when alpha is zero. An implementation that evaluates the entire product and multiplies it by zero can pass, including TRMM with a finite initial B. Poison the ignored operands with NaNs, including B for zero-alpha TRMM/TRSM, and retain independent expected outputs. This is explicitly claimed by CLM-BLAS23-ROUTINES.

5. **The whole-operand comparison omits x.** `tests/blas2_test.cc:284–286`. `CheckSymmetricMv` checks y, A and AP but never checks x. A SYMV, HEMV or corresponding band/packed implementation that overwrites x after computing y passes. Compare `Stored(px)` with `x_image.image` in every case.

6. **The CPU refusal test has dangling captures.** `tests/blas23_checks_test.cc:128–166,188–189`. `EveryRoutine` returns lambdas capturing its local complex scalar `one` by reference. Calls such as HEMV and TRSM use that scalar after its lifetime ends. Capture `one` by value or give it static storage so the `kUnavailable` evidence is well-defined.

7. **Two shape tests can pass for the wrong reason.** `tests/blas23_checks_test.cc:359,374`. The transposed `2 × 4` GEMV case supplies both an incorrect x length and an incorrect y length. The GEMM inner-dimension case also mismatches the output column count. Removing the respective y or inner-dimension check would leave these tests passing. Supply a length-two x for GEMV and a `2 × 3` B for GEMM to isolate the named failures.

8. **Hermitian diagonal handling violates the stated semantics.** `include/imce/foundation/linalg/blas23_internal.h:409–411,433–435,472–474,498` and `blas3.h:335`. The accessors copy the entire complex diagonal before extracting its real part, requiring the ignored imaginary component to be initialized. Separately, HERK with alpha zero, beta two and an infinite real diagonal produces a NaN imaginary component through complex multiplication by zero. Return references from the storage accessors, perform diagonal scaling in the real scalar type, and construct the result with an explicitly zero imaginary part. Add focused regression cases.

9. **The device claim overstates execution coverage.** `research/claims/CLM-BLAS23-DEVICE.yaml:8–9,17–19`. Right-side TRMM/TRSM launch one item per row (`blas3.h:514–517`), and the refusal tests use host-backed views without iterating through providers (`tests/blas23_checks_test.cc:194–206,231–233`). Correct the work-item description and restrict the every-path assertion to the numerical tests that actually exercise those paths.

## Record blocker

`docs/dependencies.json:11–12` changes the content bound by `research/claims/CLM-DEPS-ADR.yaml:30`, `CLM-DEPS-FETCH.yaml:50` and all three existing LINALG claims. The generated brief and prerequisite blocker reports confirm stale claims and unsound inputs. Re-verify the affected upstream nodes with fresh results and independent reviews, then record BLAS23 evidence against sound prerequisites. The provider entry itself is authorized by ADR 0016.

## Non-blocking findings

- `src/blas23_cublas.cc:94–105` permanently retains each thread's cuBLAS handle. Repeated creation of short-lived worker threads can accumulate resources.
- `tests/blas23_parity_test.cc:235–252` checks the unused triangle but omits padding rows despite its comment promising the remainder of the image is unchanged.

## Review scope

The pinned asc-cpp inventory matches the 66 level-2 and 30 level-3 routine/type combinations. The dense exact definitions and chosen-solution construction are independently derived. The committed diff respects output ownership and layer boundaries, and no existing test was weakened.

I reviewed commit `4589ee9cd7d4` without building or running tests. The evidence round was still underway, so its outstanding results are outside this verdict.

VERDICT: return
