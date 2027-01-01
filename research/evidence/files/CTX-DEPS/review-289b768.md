SUBJECT: 6addb8910424b71d0aa8a9591eebeab9eb18774fe5d87c11f0eeabff36b3a9c1

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

### Findings ledger

| Previous finding | State |
|---|---|
| Previous evidence uncommitted and GCC integration pending | Fixed. GCC-20 and CLANG-22 record 432/432 passing tests. The intervening CLANG-21 failure is preserved. |
| Incorrect SSL failure attribution | Withdrawn. The historical records preserve the failures. No new evidence contradicts the withdrawal. |
| CUDA-11 log and record name different commits | Open, non-blocking. The historical discrepancy remains outside both claims’ cited evidence. |
| F1 — Unconditional dependency inventory | Fixed. The claim remains scoped to the default `cpu-debug` configuration. The additional providers default to OFF. |

### New blocking finding

**F2 — The CUDA consumer test expects the wrong host compiler version.**

`cmake/dependencies/tests/CMakeLists.txt:65-68,87-88` derives the expected compiler family and major version from `CMAKE_CXX_COMPILER_ID` and `CMAKE_CXX_COMPILER_VERSION`, including in CUDA builds. The comment assumes that the CUDA host compiler equals the C++ compiler. The amended toolchain invalidates that assumption.

**Failing scenario.** Follow the documented configuration at `cmake/dependencies/tests/CMakeLists.txt:5-10` with CUDA 12.9, `CMAKE_CXX_COMPILER=g++-15` and `CMAKE_CUDA_HOST_COMPILER=g++-14`. This is the compiler split specified by amended ADR 0002, line 146.

CMake supplies `IMCE_EXPECT_CXX_MAJOR=15`. The CUDA translation unit reports `__GNUC__=14` through its host compiler. Consequently, `consumer_test.cc:42-54` fails its major-version assertion even when nvcc uses exactly the intended host compiler.

This contradicts `research/claims/CLM-DEPS-FETCH.yaml:9-16`, which states that the CUDA consumer test passes and verifies the configured host compiler. The defect is visible by inspection independently of the pending device run.

**Fix.** In CUDA mode, obtain the expected compiler family and major version independently from the configured CUDA host compiler, using the pinned toolchain information or a direct host-compiler identification probe. Retain the existing C++ compiler expectation in CPU mode. Preserve both assertions and verify the split GCC 15/GCC 14 configuration during phase 2.

### Incremental review

The generated brief matches the requested HEAD and subject. I reviewed the committed range `e7e9f0a43fdf..289b7681ab46`, including the relevant commit messages, claim changes, implementation, tests and evidence records.

**A1 — Dependency agreement.** The amendment to ADR 0003 preserves the two engine libraries, versions, licences, consumers and alternatives. The manifest checker and its 13 mutant cases remain intact. The amendment distinguishes historical CUDA 13.3 verification from the new CUDA 12.9 configuration.

`docs/dependencies.json` is a shared path under `docs/OS.md` §2. CTX-DEPS binds the engine inventory, while provider entries are attributed to their declared consuming nodes. The reviewed range adds FFTW, cuFFT and HDF5.

| Provider | Assessment |
|---|---|
| FFTW | Consistent with ADR 0016 and CTX-F-FFT’s optional host-library discovery. |
| cuFFT | Consistent with ADR 0016 and CTX-F-FFT’s optional CUDA Toolkit discovery. |
| HDF5 | Consistent with ADR 0016 and `foundation/io/data/CMakeLists.txt:36-47`, including minimum version 1.14, serial C library, private linkage and default OFF. |

The HDF5 entry belongs to CTX-F-DATAIO. It introduces no fetched engine dependency and requires no additional ADR 0003 decision-table row.

**A2 — Pinned versions and offline caching.** The CUDA setup call precedes `enable_language(CUDA)` as required. The shared toolchain module supplies the compatibility include and compiler-major check. The dependency selection, archive verification, independent version expectations, offline-cache checks, tampering checks and override checks remain unchanged. F2 prevents acceptance of the amended compiler-verification claim.

No acceptance test was weakened. The reviewed changes preserve the layer rules and engine invariants.

### Non-blocking observations

- The CUDA 12.9 device run and replacement of CUDA-19 evidence remain phase-2 work, as directed. Their absence is separate from F2.
- The previous integration failures have passing successor records. The historical failures remain recorded.
- The local CTX-DEPS raw logs are absent. `docs/OS.md:331-345` expressly permits their deletion. I inspected the committed evidence records and excerpts but could not independently recompute their raw-output digests.
- The earlier observations concerning optional provider minimum-version enforcement and cuSPARSE ownership remain outside the two CTX-DEPS claims.

No project build or ctest was run during this review.

VERDICT: return
