SUBJECT: 5fa925f44712dd79c89a138595405231b5c632af18520e68a6a0786f5fb530cd

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Factory aliasing | Fixed | Structural checks and regression tests remain intact. |
| 2. `ToDense` overlap | Fixed | All three storage spans remain protected. |
| 3. Signed overflow | Fixed | Allocation and sorting safeguards remain intact. |
| 4. Product bound | Fixed | A2 retains the full mathematical product. |
| 5. Unit diagonal | Fixed | Solve conventions and NaN coverage remain intact. |
| 6. Truncated exact comparisons | Fixed | `ExactOf` retains its range and integrality checks. |
| 7. Dependent copy expectations | Fixed | CSC and COO expectations remain independent. |
| 8a. Convention coverage | Fixed | Finite and componentwise NaN checks remain intact. |
| 8b. Refusal coverage | Fixed | Immediate output preservation checks remain intact. |
| 9. Diagonal dominance | Fixed | Rounding margin and independent assertions remain intact. |
| 10. Empty-provider check | Fixed | JSON checks and the `provider_off` mutant remain intact. |
| Empty-row worst ratios | Fixed | Both maxima include the regression. |
| Triangular solve reference description | Fixed | A1 retains the independent exact reference description. |
| Non-blocking cuSPARSE discrepancy | Fixed | CTX-F-FACTOR A3 now owns the provider and its tests. |
| Non-blocking complex division overflow | Open | Intermediate overflow remains outside the stated bound. |
| Non-blocking CMake comment | Fixed | The correct support header remains named. |
| **New F1. CUDA documentation coverage** | **Open** | **Blocking.** A1 claims a documentation check excluded from both CUDA runs. |
| **New F2. CUDA compilation coverage** | **Open** | **Blocking.** A2 attributes nvcc compilation and GPU registration to tests that use the host compiler. |

## Blocking findings

### F1. A1 overstates CUDA documentation coverage

`research/claims/CLM-SPARSE-FORMATS-BLAS.yaml:50–54`

The claim explicitly includes `imce.foundation.sparse.docs` among the checks that pass in the CUDA builds of CLM-SPARSE-DEVICE.

**Failing scenario.** Both proposed CUDA commands succeed. The documentation test carries `foundation;docs` (`foundation/sparse/CMakeLists.txt:119–126`). The toolkit run excludes it through `-LE '^(once|docs|gpu)$'`, and the device run excludes it through `-L '^gpu$'`. Neither CUDA record establishes the asserted documentation result.

**Fix.** Attribute the documentation check to the CPU runs that include it. Limit the CUDA assertion to the checks selected by the toolkit and device commands.

### F2. A2 overstates which sparse tests nvcc compiles

`research/claims/CLM-SPARSE-DEVICE.yaml:17–20`

The sentence says the tests of `foundation/sparse` are compiled by nvcc, registered again with `.cuda` names and labelled `gpu`.

**Failing scenario.** In either CUDA preset, the toolkit run selects `imce.foundation.sparse.no_exceptions`, `.interface` and the interface mutants. These checks do not receive `.cuda` registrations or GPU labels. The interface probe explicitly uses `CMAKE_CXX_COMPILER` (`foundation/sparse/CMakeLists.txt:129–139`, `foundation/sparse/cmake/check_interface.cmake:107–112`), which the preset sets to `g++-15`. The no-exceptions target also compiles a C++ source.

Only the four GoogleTest executables receive the CUDA source substitution and duplicate GPU registrations (`foundation/sparse/CMakeLists.txt:63–87`).

**Fix.** Restrict the nvcc and GPU-registration assertion to the four GoogleTest executables, naming `formats`, `conversions`, `sparse_blas` and `device_parity`. Describe the host-compiled auxiliary checks separately if needed.

## Non-blocking findings

The complex division limitation remains unchanged. The stated applicability conditions and the repository's intermediate-overflow rule exclude that counterexample.

## Review coverage

The generated brief matches HEAD `cf98ac20ed47` and the requested subject. I inspected the incremental diff and relevant commit messages, both claims, the context, historical evidence, sparse test registrations and sources, presets, toolchain pins and remote runner.

The revised toolkit exclusion and device inclusion expressions agree with their respective coverage descriptions. The CUDA presets select architecture 86 and CUDA host compiler `g++-14`. The toolchain pins nvcc 12.9.86 and GCC 14.3.0. The runner records the selected GPU and toolchain.

The node-owned implementation, tests and interface remain unchanged since the reviewed commit. The nested cuSPARSE extension belongs to CTX-F-FACTOR. A1 and A2 retain their independent numerical references and acceptance coverage. I found no weakened test, layer violation or engine-invariant violation.

The round-five records concern the earlier subject. Fresh results remain outstanding as anticipated and are not grounds for this verdict. Both blocking findings concern the accuracy of the claim wording under the proposed commands.

I did not build the project or run CTest.

VERDICT: return
