SUBJECT: 58530a041f879711239e5550ba1449eb9c38d760b7d3eb9d42cbaf0a64d89e54

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

### Findings ledger

| Previous finding | State |
|---|---|
| Previous evidence uncommitted and GCC integration pending | Fixed. The previous round's passing results, review and seals are committed. |
| Incorrect SSL failure attribution | Withdrawn. The historical records preserve the actual failures. No new evidence contradicts the withdrawal. |
| CUDA-11 log and record name different commits | Open, non-blocking. The historical discrepancy remains irrelevant to the current claims. Neither cites CUDA-11. |
| F1 — Unconditional dependency inventory | Fixed. The claim remains scoped to the default `cpu-debug` configuration. All four newly registered providers default to OFF. |

### New findings

No new blocking defects.

### Incremental review

The generated brief matches the requested subject at `8bc103c6a7b6`. I reviewed the committed range from `19a671960b69`, including its commit messages, claim changes, provider wiring and evidence records.

**A1 — Dependency agreement.** The changes at `docs/dependencies.json:12-15` register four optional providers. The `engine` list, ADR 0003, acceptance items and claim statements remain unchanged. `check_manifest.py` continues to compare the two pinned engine dependencies against ADR 0003, including versions, licences, consumers and alternatives. All 13 mutant cases remain intact.

The provider entries agree with ADR 0016 and the consuming implementations, subject to the observations below.

| Provider | Discovery and consumer |
|---|---|
| LAPACK | `foundation/linalg/factor/CMakeLists.txt:48-53` uses `find_package(LAPACK)` and `LAPACK::LAPACK`. The wrapper documents the LP64 interface. |
| cuSOLVER | `foundation/linalg/factor/CMakeLists.txt:56-65` requires CUDA and discovers `CUDA::cusolver` through CUDAToolkit 12.0. |
| cuSPARSE | `foundation/sparse/cusparse/CMakeLists.txt:45-53` requires CUDA and discovers `CUDA::cusparse` through CUDAToolkit 12.0. |
| OpenMP | `foundation/runtime/exec2/CMakeLists.txt:39-43` discovers the CXX component and links `OpenMP::OpenMP_CXX`. |

The licence descriptions agree with ADR 0016. None of these providers is fetched or vendored. CTX-F-FACTOR A3 explicitly assigns the four shared-manifest entries to that node, including the outstanding OpenMP registration.

**A2 — Pinned versions and offline caching.** `ImceDependencies.cmake` continues to select dependencies exclusively from `engine` and verify downloaded and cached archives against their SHA-256 pins. The consumer tests independently obtain expected versions from the manifest and compare them with the fetched sources. The offline, environment-cache, tampering, override and wrong-pin checks remain unchanged.

The new providers introduce no default CPU dependency. Their discovery and linking remain within `foundation`. No acceptance test was weakened, and the reviewed change preserves the layer rules and engine invariants.

### Non-blocking observations

- `docs/decisions/0016-…:55` still assigns cuSPARSE to CTX-F-SPARSE. The subsequent lead decision, CTX-F-FACTOR A3 and the current capability manifest explain the reassignment. The dependency entry identifies the actual implementing node.
- The documented LAPACK 3.11 and OpenMP 4.5 minimum versions are not enforced by their respective `find_package` calls. ADR 0016 requires recording minimum versions. Neither CTX-DEPS claim promises enforcement of optional system-provider versions.
- All five committed results for the current subject have matching raw-output SHA-256 digests. GCC-18 and CLANG-19 pass all six standalone tests. CUDA-19 passes all four.
- IMCE-GCC-19 and IMCE-CLANG-19 each record 431 of 432 tests passing. The sole failure is `imce.capabilities.manifest`, concerning the cuSPARSE test ownership addressed by `docs/capabilities.yaml:243-251`. Neither failure is concealed or cited as a pass.
- Passing successor integration records and renewed claim seals remain necessary before gluing. The `-20` results were not committed at the reviewed HEAD. This acceptance covers the reviewed content and claim specifications without certifying those pending results.

No project build or test was run during this review.

VERDICT: accept
