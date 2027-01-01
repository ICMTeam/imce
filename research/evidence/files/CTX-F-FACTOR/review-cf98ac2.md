SUBJECT: d8d40015f3c0ab00ee533d5c49031af1a4b1f0d61bf941a04c890aca9821bf58

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Completion algorithm and regression preserved. |
| 2. Mixed-scale Jacobi | Fixed | Scaled normalization and cutoff preserved. |
| 3. Exactly singular LU | Fixed | Reciprocal-condition checks preserved. |
| 4a. LU accuracy specification | Fixed | Frobenius bound preserved. |
| 4b. LU growth regression | Fixed | Normwise assertion preserved. |
| 5. Infinite solutions | Fixed | Overflow regressions preserved. |
| 6. Empty pivoted QR | Fixed | Zero-row handling preserved. |
| 7. Dense refusal preservation | Fixed | Individual operand snapshots preserved. |
| 8. Provider Cholesky threshold | Fixed | Equality and adjacent-value regressions preserved. |
| 9. Least-squares parity | Fixed | Independent solution and residual checks preserved. |
| 10. General eigenvalue parity | Fixed | Nonfinite rejection and matching regressions preserved. |
| 11. Other provider bounds | Fixed | Numerical checks preserved. |
| 12. Condition-number description | Fixed | Matrix families and condition measure remain distinguished. |
| 13. LP64 preflight | Fixed | Accessible output elements remain checked. |
| 14. Missing sparse diagonal | Fixed | Structural validation preserved. |
| 15. SpMM common order | Fixed | Both singleton-layout regressions preserved. |
| 16. Sparse refusal and convention checks | Fixed | Previous checks preserved. |
| 17. Host scaling allocation | Fixed | Checked allocation preserved. |
| 18. Mixed-scale singular-value accuracy | Fixed | Individual relative-error checks preserved. |
| 19. Wilkinson permutation | Fixed | Pivot expectations preserved. |
| N1. Nonfinite dense inputs | Open | Previous out-of-domain limitation remains. |
| N2. Sparse scalar domain | Open | Constant-cost scalar-domain refusals remain absent. |
| N3. ADR 0016 selection | Open | Separate cuSPARSE interface unchanged. |
| N4. LP64 discovery | Open | LAPACK integer ABI discovery remains unconstrained. |
| N5. Francis iteration limit | Fixed | Corrected iteration limit preserved. |
| N6. CUDA handle lifetime | Open | Thread-local handles still lack destruction. |
| Large leading dimension | Open | Address reservation failure can still skip the regression. |
| Growth regression sensitivity | Fixed | Maximum-residual and Frobenius assertions preserved. |
| 20. Componentwise LU assertion | Fixed | Individual row allowances preserved. |
| 21. Subnormal-column zeroing regression | Fixed | Nonzero output initialization and exact-zero assertions preserved. |
| Previous two-return process observation | Open | Historical deviation remains disclosed. No new occurrence identified. |
| **F1. CUDA device refusal wording** | **Open** | **Blocking. A1 contradicts both provider-enabled CUDA builds.** |
| **F2. Provider-free parity coverage** | **Open** | **Blocking. A2 incorrectly restricts what the parity test checks.** |

## Blocking findings

### F1. A1 still describes CUDA builds without cuSOLVER

**Location:** `research/claims/CLM-FACTOR-ROUTINES.yaml:57–61`.

The claim ends with:

> the CUDA builds (debug and release), where device operands are refused (kUnavailable without cuSOLVER).

Both proposed CUDA configurations explicitly enable `IMCE_WITH_CUSOLVER=ON`. The statement that device operands are refused is false in those configurations.

**Failing scenario.** In either CUDA preset, supply a valid nonsingular device matrix to `LuFactor` with the default provider selected.

- `foundation/linalg/factor/src/dense_factor.cc:123–137` dispatches supported device operations to cuSOLVER.
- `foundation/linalg/factor/tests/factor_checks_test.cc:638–685` expects `kUnsupported` for unsupported operations and explicitly bypasses the blanket device refusal checks when cuSOLVER is built.
- `foundation/linalg/factor/tests/factor_parity_test.cc:78–98,119–130,378–392` selects cuSOLVER, creates device operands and requires successful LU factorization.

A passing device parity test therefore demonstrates a counterexample to the A1 sentence. Neither proposed CUDA run exercises the former provider-disabled configuration.

**Fix.** Update A1 to identify the two provider-enabled CUDA presets and their recorded GPU and toolkit environment. State that supported device operations run through cuSOLVER, unsupported device operations return `kUnsupported`, and builds without cuSOLVER check `kUnavailable`. Attribute the latter coverage to the CPU builds. Retain the corrected toolkit/device coverage split.

### F2. A2 incorrectly says provider-free parity tests check only provider availability

**Location:** `research/claims/CLM-FACTOR-PROVIDERS.yaml:45–46`.

The claim states:

> in builds without a provider the parity test only checks that it is not built in.

**Failing scenario.** Configure an ordinary provider-free `gcc-debug` CPU build. Both optional dense providers are absent, so `Providers()` returns an empty vector. Nevertheless, `factor_parity_test.cc` executes additional checks:

- Lines 840–860 exercise the eigenvalue matcher against repeated and nonfinite spectra and exact matching.
- Lines 862–891 explicitly insert `Which::kImce` into the initially empty provider list and check the Cholesky threshold at equality and both adjacent representable values, for both precisions.

For example, an IMCE implementation accepting a Cholesky pivot exactly at the threshold would fail this parity executable even if both provider-availability checks were correct.

This restriction predates the current wording edit, but remains false in the reviewed claim under the specified CPU commands.

**Fix.** Replace the restrictive sentence with wording such as:

> In builds without either provider, the parity executable checks provider absence, the IMCE Cholesky threshold and the eigenvalue matcher. Cross-provider comparisons run when the corresponding provider is built.

No test change is necessary.

## Acceptance and configuration review

| Acceptance | Assessment |
|---|---|
| A1 — CLM-FACTOR-ROUTINES | Numerical and refusal regressions preserved. The CUDA configuration description requires F1. |
| A2 — CLM-FACTOR-PROVIDERS | Provider-enabled CUDA coverage and LAPACK configuration are consistent with the proposed commands. The provider-free description requires F2. |
| A3 — CLM-FACTOR-CUSPARSE | Revised device parity and CPU refusal wording agrees with the build configuration and test branches. |

The following aspects of the proposed evidence round are consistent with the committed sources.

- `CMakePresets.json` and `cmake/presets/base.json` select debug and release CUDA builds, architecture 86, `IMCE_RUNTIME_CUDA=ON`, GCC 15 for C++ and GCC 14 as the CUDA host compiler.
- `cmake/toolchain.json` pins nvcc 12.9.86 and g++-14 14.3.0.
- The four command-line CUDA provider options enable the corresponding providers.
- Both node CMake files assign `foundation;gpu` to their numerical test executables in CUDA builds. Their `no_exceptions` tests carry `foundation`, and their documentation tests carry `foundation;docs`.
- The corrected toolkit command uses one exclusion expression against the build directory. It excludes tests carrying any of `once`, `docs` or `gpu`. The device command selects the GPU-labelled tests. The revised A2 and A3 toolkit coverage wording accurately describes this division.
- The CPU cuSPARSE refusal path is exercised by `foundation/sparse/cusparse/tests/cusparse_parity_test.cc:104–134` and the corresponding refusal tests in `cusparse_test.cc`.
- The proposed LAPACK CPU configuration enables the existing `find_package(LAPACK REQUIRED)` integration. The supplied prefix is consistent with the stated installation. The actual resolved libraries remain to be established by the forthcoming run.
- `docs/dependencies.json:13–16` retains the LAPACK, cuSOLVER, cuSPARSE and OpenMP entries required by A3.

## Incremental scope and implementation

The requested commit range spans intervening repository integration history. Within the two owned implementation directories, it contains two production-source changes beyond the wording round.

| Commit | Change | Assessment |
|---|---|---|
| `158231a` | Include `cublas_v2.h` before `cublas_api.h` in `factor_cusolver.cc`. | CUDA 12 compatibility change, confined to the provider guard. |
| `61e21ac` | Introduce `MachineEpsilon<T>()` in `factor_kernels.h` and use it in three iteration helpers. | Returns the same `std::numeric_limits<T>::epsilon()` expression previously used directly. No numerical change identified. |

The scope H commits `fd521b4` and `cf98ac2` update the provider and cuSPARSE statements. The A1 statement retains its earlier CUDA description.

Neither owned test directory changed across the requested range. No assertion was removed, skipped or loosened. The independent numerical references remain intact. The implementation changes remain within `foundation` and introduce no identified layer or engine-invariant violation.

## Non-blocking findings

The six previously open technical observations remain unchanged.

- **N1. Dense nonfinite inputs.** Previous out-of-domain limitation in `foundation/linalg/factor/src/dense_factor.cc`.
- **N2. Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605`.
- **N3. Provider selection.** The separate cuSPARSE entry points remain explicitly disclosed.
- **N4. LP64 discovery.** `foundation/linalg/factor/CMakeLists.txt:51`.
- **N6. CUDA resources.** Thread-local handles in `factor_cusolver.cc` and `sparse_cusparse.cc`.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943`.

The earlier two-return process deviation remains a historical observation.

A1 also retains the separate GCC release configuration with `-march=x86-64-v3`. The standard release preset does not set that flag. Preserve the dedicated FMA run when refreshing A1 evidence, as previously done in `EVD-FACTOR-FMA-1`. I treat this as an outstanding evidence requirement under the stated unchanged CPU workflow.

## Evidence integrity

The generated brief matches the requested subject and HEAD `cf98ac20ed47`.

The committed previous review report has SHA-256 `0a28a879d70b5463b2c7895a4760865a3fcbb24300e9b2968d114d4362c86090`, matching `EVD-FACTOR-REVIEW-9`. Its reviewed commit, subject, passing verdict and supported claims agree with the quoted review.

The brief identifies stale claims, active prerequisites and outstanding integration evidence. The forthcoming CUDA 12 and CPU results remain pending as disclosed. Their absence is not a reason for this return.

I performed a read-only review of the committed changes, configuration, tests and records. I did not build the project or run CTest.

Both blocking findings can be corrected in claim wording while preserving the existing tests.

VERDICT: return
