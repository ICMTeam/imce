# 0002. Toolchain, platforms and conventions

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-04 |
| Unit | S1.1 |
| Supersedes | none |

## Context

S3 needs a fixed toolchain to write the build and the CI. The coding and
documentation standards are drafts that become binding with this record.

Sources, cited by tag in the tables below:

| Tag | Source |
|---|---|
| H | [`docs/environment/gpu-host.md`](../environment/gpu-host.md), commands run on the GPU host on 4 December 2026 |
| H-cfg | `/usr/local/cuda-13.3/targets/x86_64-linux/include/crt/host_config.h` lines 135–137 and 150–151 on the GPU host: `nvcc` 13.3 rejects GCC later than 15 and Clang 22 or later |
| RN | CUDA Toolkit 13.3 Update 1 release notes, <https://docs.nvidia.com/cuda/archive/13.3.1/cuda-toolkit-release-notes/index.html>, read 4 December 2026: Table 3, "CUDA 13.3 GA" and "CUDA 13.3 Update 1" need driver `>=610.43.02`, Windows column `N/A`; Table 2, minor-version compatibility for 13.x is `>= 580` |
| RN-cur | Current release notes (13.5), <https://docs.nvidia.com/cuda/cuda-toolkit-release-notes/index.html>, read 4 December 2026: "CUDA 13.3 \| R610", "CUDA 13.5 \| R620"; "CUDA 13.5 new features and newly enabled platforms require an R620 or later driver" |
| COMPAT | <https://docs.nvidia.com/deploy/cuda-compatibility/minor-version-compatibility.html>, read 4 December 2026: "CUDA 13.x \| >= 580 \| N/A (backward compatibility applies for newer drivers)" |
| IG | Installation Guide for Linux 13.3, <https://docs.nvidia.com/cuda/archive/13.3.1/cuda-installation-guide-linux/index.html>, read 4 December 2026: Table 1 lists Ubuntu 26.04 LTS; Table 3, x86_64: GCC `6.x - 15.x`, Clang `7.x - 21.x`; section 2.3.2: C++20 needs GCC >=10.x, Clang >=11.x |
| PG | CUDA Programming Guide 13.3, section 5.3 "C++ Language Support", <https://docs.nvidia.com/cuda/archive/13.3.1/cuda-programming-guide/05-appendices/cpp-language-support.html>, read 4 December 2026 |
| WSL | CUDA on WSL User Guide (v13.5), <https://docs.nvidia.com/cuda/wsl-user-guide/index.html>, read 4 December 2026 |
| GH | GitHub runner images, read 4 December 2026: <https://github.com/actions/runner-images/blob/main/images/ubuntu/Ubuntu2604-Readme.md> (image 20261122.9.1: GNU C++ 13.4.0, 14.3.0, 15.2.0; Clang, clang-format and clang-tidy 20.1.8, 21.1.8, 22.1.2; CMake 4.5.1; Ninja 1.13.2; Python 3.14.4), <https://github.com/actions/runner-images/blob/main/images/ubuntu/Ubuntu2404-Readme.md> (image 20261122.23.1: GNU C++ up to 14.2.0; Clang up to 18.1.3), and <https://github.com/actions/runner-images/blob/main/README.md> (`ubuntu-latest` is `ubuntu-26.04`) |
| ACM | `../imce-refs/asc-cmake/docs/compatibility.md:27`: "Minimum CMake is 3.25." |
| ACP | `../imce-refs/asc-cpp` at `956a0c9`; file and line given in each row |

Facts that shape the choices:

- The GPU host is Ubuntu 26.04.1 under WSL 2, with GCC 15.2.0 and 14.3.0, no
  Clang, no MSVC, and CUDA Toolkits 13.3.1 and 12.9.2 (H).
- The Windows driver is 617.42 and the WSL user-mode driver 615.78.05 (H).
  Both are in branch R610 or later, so the driver meets CUDA 13.3's
  `>=610.43.02` (RN). CUDA 13.5 needs R620 for its new features (RN-cur), so
  13.3 is the newest installed toolkit that this driver fully supports.
- Under WSL, "Concurrent CPU/GPU access is not supported" for managed memory
  (WSL). Package F3 must not rely on it.
- The GPU is the laptop RTX 3060 with 6144 MiB (H). PLAN.md section 3 sizes
  problems for "one consumer GPU (RTX 3060)" and does not give the memory.

## Options

| Item | Option | For | Against |
|---|---|---|---|
| CI runner image | `ubuntu-26.04` (`ubuntu-latest`) | Same OS release as the GPU host; GCC 15 and Clang 21 are present (GH) | The image is new; its contents can change when `latest` moves |
| CI runner image | `ubuntu-24.04` | Older and settled | No GCC 15, no Clang newer than 18 (GH); differs from the host |
| CUDA Toolkit | 13.3 | Installed; supported by the driver (RN); supports GCC 15 and C++20 (IG) | Not the newest 13.x |
| CUDA Toolkit | 13.5 | Newest | Not installed; new features need R620, which the host does not have (RN-cur) |
| CUDA Toolkit | 12.9 | Installed | Older major; its `nvcc` rejects GCC 15 (`host_config.h:141` in 12.9) |
| Clang | 21 | Newest major that `nvcc` 13.3 accepts (IG, H-cfg); on `ubuntu-26.04` (GH) | Not on the GPU host (H): the lead must install it there, or Clang runs in CI only |
| Clang | 22 | Newest on the runner (GH) | `nvcc` 13.3 rejects it as host compiler (H-cfg) |

## Decision

One row per item. The lead accepted every row on 2026-12-04.

### Toolchain and platforms

| Item | Proposed | Evidence | Lead |
|---|---|---|---|
| Operating systems supported in v1.0 | Linux x86_64 only. The GPU host runs Linux under WSL 2, so no other OS is needed. | H (Ubuntu 26.04.1, WSL 2) | accept |
| CPU compilers and minimum versions | GCC 15 and Clang 21; each is also the minimum. CI runs on the runner label `ubuntu-26.04`, never `ubuntu-latest`. | H (GCC 15.2.0; Clang not installed); GH (GCC 15.2.0, Clang 21.1.8 on `ubuntu-26.04`); IG (C++20 needs GCC >=10, Clang >=11) | accept |
| CUDA Toolkit and its host compiler | Superseded by the amendment of 2027-01-01 below (CUDA 12.9, host compiler GCC 14). Originally: CUDA Toolkit 13.3, host compiler GCC 15. Driver: R610 or later, `>=610.43.02`. | H (`nvcc` V13.3.73; driver 617.42 / 615.78.05); RN (13.3 needs `>=610.43.02`); IG (13.3 supports GCC 6.x–15.x, C++20 with GCC >=10); H-cfg (`__GNUC__ > 15` rejected) | accept |
| `CMAKE_CUDA_ARCHITECTURES` | `86` | H (`nvcc --list-gpu-arch` lists `compute_86`; RTX 3060); ACP `CMakePresets.json:143` uses `"86"`; WSL (CUDA Toolkit 13.x supports Turing and later; the RTX 3060 is Ampere) | accept |
| CMake minimum, generator | CMake 3.25 or later; Ninja | ACM; ACP `CMakePresets.json:3-5` (minimum 3.25); H (CMake 4.4.4, Ninja 1.13.2); GH (CMake 4.5.1, Ninja 1.13.2) | accept |
| Language level | C++20 for C++ and CUDA, compiler extensions off, warnings as errors in CI | ACP `docs/architecture/decisions/0003-namespace-and-source-policy.md:19` ("Strict C++20, `CXX_EXTENSIONS=OFF`"); ACP `tests/utilities/CMakeLists.txt:5-6` (warnings as errors); PG 5.3 (`--std=c++20` is accepted) | accept |
| GPU memory for problem sizing | 6 GB: benchmark and test problems fit in the 6144 MiB of the GPU host | H (RTX 3060 Laptop GPU, 6144 MiB); lead's answer of 2026-12-04 | accept |
| C++20 features not usable in `.cu` files | Modules and coroutines. `<=>` in device code may need the host `<compare>` to be usable on the device and `--expt-relaxed-constexpr`, so IMCE does not use it in device code. Device code calls `cuda::std::`, not `std::`. | PG Table 37: "Modules" ❌, "Coroutines" ❌, every other C++20 row ✅; PG 5.3.14.1 on `<=>`; the 13.5 guide, section 5.3.11.3 (<https://docs.nvidia.com/cuda/cuda-programming-guide/05-appendices/cpp-language-support.html>, read 4 December 2026), recommends the `cuda::std::` equivalents; the 13.3 text of that section was not read verbatim | accept |

### Coding standard

One row for each row of section 2 of
[`CODING_STANDARD.md`](../CODING_STANDARD.md). The draft's choice is shown;
the Lead column holds the lead's decision.

| Item | Draft choice | Evidence for the references' practice | Lead |
|---|---|---|---|
| Line length | 80 | ACP `.clang-format:5`; MdeCpp `CPPLINT.cfg:5` (100) | accept |
| Tools | clang-format and clang-tidy, warnings as errors | ACP `.clang-tidy:59`, `CONTRIBUTING.md:71-81`; MdeCpp `CLAUDE.md:307` (cpplint). Neither tool is on the GPU host (H); both are on `ubuntu-26.04` at 21.1.8 (GH) | accept |
| Recoverable errors | `Status` and `Result<T>` | ACP `docs/architecture/decisions/0004-error-and-exception-policy.md:54-55, 68`, `docs/api/conventions.md:10`; MdeCpp `generic/core/error.h:27-37`, `generic/core/error.cc:17-20` | accept |
| Internal namespaces | asc-cpp's form, `internal` in the name, specific to the file | ACP `docs/architecture/decisions/0003-namespace-and-source-policy.md:16-17`; MdeCpp `CLAUDE.md:279`, `generic/array/expr.h:90` | accept |
| Scalar type | Explicit | ACP `include/asc/dense/array.h:39`; MdeCpp `config/config.h:32-35, 42`, `CMakeLists.txt:175-179` | accept |
| Index types | asc-cpp's aliases | ACP `include/asc/core/types.h:35, 44, 71`; MdeCpp `CLAUDE.md:292` | accept |
| Include path | `imce/<layer>/<file>.h` under `<layer>/include/` | ACP `src/utilities/timer.cc:1`; MdeCpp `odeint/imex.h:15-18` | accept |
| File header | One SPDX line; no author banner | ACP: no `SPDX` or `Copyright` line in `include/`, `src/`, `tests/` (`grep -rlE "SPDX\|Copyright"`); MdeCpp `odeint/imex.h:1-8` | accept |
| Tests | Decided in ADR 0003 | ACP `tests/utilities/test_support.h:9`, `tests/utilities/CMakeLists.txt:18-21`; MdeCpp `CLAUDE.md:90, 126-129`, `tests/common/common.h:47` | accept |
| Doc comments | asc-cpp's form | ACP `include/asc/utilities/timer.h:28-34`, `docs/Doxyfile.in:79`; MdeCpp `CLAUDE.md:301` | accept |

Changes to section 3 of the coding standard, accepted with this record and
made in it:

1. 3.7: pin clang-format and clang-tidy to the chosen Clang major (21), as
   asc-cpp pins its tools to Clang 18 (`CONTRIBUTING.md:71`). Formatting
   output differs between majors.
2. 3.1: add "CUDA translation units also compile as C++20 with extensions
   off, and do not use the features listed in ADR 0002".
3. 3.9: add "No code relies on concurrent CPU and GPU access to managed
   memory", since WSL does not support it (WSL).
4. 3.13: Python is the language of repository tooling, as the
   tooling-language row below says.

### Documentation standard

| Item | Draft choice | Evidence | Lead |
|---|---|---|---|
| Doxygen form | `/** ... */` with `@` commands, `@param` with direction, `@ingroup imce_<layer>`, Doxygen in CI with warnings as errors (section 2.2, 2.4) | ACP `include/asc/utilities/timer.h:28-34`, `docs/Doxyfile.in:74-79`, `CONTRIBUTING.md:100-111`. Doxygen is not on the GPU host (H), so it runs in CI unless the lead installs it | accept |
| Rule against filler text | A sentence equally true of any other declaration in the file is deleted (section 2.3) | ACP `include/asc/utilities/timer.h:31-32, 47-48, 82` show the repeated sentence and a brief that restates the name | accept |
| Mathematics documents | Each numerical kernel and solver has `docs/mathematics/<topic>.md`, written before the code (section 3) | Neither reference has them: ACP `docs/` has no mathematics folder; MdeCpp `docs/` holds only migration notes and `memory.md` | accept |

### Tooling language

| Item | Proposed | Evidence | Lead |
|---|---|---|---|
| Tooling language | Python 3, standard library first, for repository checks, schema validation and data export. Tooling is never linked into the product. | PLAN.md decision 2 reads: "C++ first (C++20). Python only for model training and as a binding. `asc-xde` and `asc-no` do not feed IMCE." Accepting this row **extends where Python may be used** beyond that decision, to repository tooling. If the lead rejects it, the alternative is CMake script for checks and C++ for validation. ADR 0001 records this as an open point for S1.1. The repository already has Python checks (`tools/check_tasks.py`, `tools/check_scope.py`). Python 3.14.4 is on the host (H) and the runner (GH). | accept |

## Consequences

- S3.1 writes presets for GCC 15 and Clang 21 with Ninja, CMake 3.25 as the
  minimum, C++20 with extensions off, and CUDA 13.3 with GCC 15 as host
  compiler and architecture 86. CI uses the runner label `ubuntu-26.04`.
- The lead installed Clang 21, clang-format 21, clang-tidy 21 and Doxygen on
  the GPU host on 2026-12-04 (see `gpu-host.md`), so every check also runs
  there. They are installed under versioned names (`clang-21`,
  `clang-tidy-21`); build files name them so.
- MSVC, Windows and macOS builds are out of scope for v1.0.
- Moving to a newer CUDA Toolkit needs a driver of branch R620 or later and
  a new record. So does a change of runner image.
- The two standards are binding from this record. Benchmark sizes in unit
  S7.1 assume 6 GB of GPU memory.

## Amendment of 2027-01-01: CUDA 12 on the test host (M1 layer end)

The lead decided on 2026-12-28 that the GPU tests move to CUDA 12
("GPU测试需要退化为支持CUDA 12"), and on 2026-12-30 that the switch is made
in the M1 layer-end change; since 2026-12-27 every IMCE test runs on the
remote test host. That host has six RTX A6000 (compute capability 8.6)
with driver 550.67, whose CUDA support ends at 12.x, and an Ubuntu 26.04
userland with glibc 2.43, GCC 15.2.0 and GCC 14.3.0.

| Item | Decision | Reason |
|---|---|---|
| CUDA Toolkit | 12.9.1 (`nvcc` V12.9.86), the newest 12.x, installed as NVIDIA's redistributable archives in the test host's tool directory | Driver 550.67 runs CUDA 12 applications through CUDA's minor-version compatibility; the build embeds `sm_86` code, so no PTX of a newer toolkit is compiled by the older driver |
| CUDA host compiler | GCC 14 (`g++-14`, `CMAKE_CUDA_HOST_COMPILER` in the `cuda` presets); the C++ compiler of every layer stays GCC 15 or Clang 21 | `nvcc` 12.9 rejects GCC later than 14 (`host_config.h`) |
| glibc 2.41 or later | `cmake/cuda/imce_cuda12_glibc_compat.h`, force-included into every CUDA translation unit, renames glibc's six declarations of `sinpi`, `cospi` and `rsqrt` (double and float) during `nvcc`'s passes only | glibc 2.41 declares them `noexcept`, CUDA 12.9's `math_functions.h` without it, and `nvcc` stops at the conflict; the header does nothing outside `nvcc` (test `imce.build.cuda.compat_inert`) |
| Pinned versions | `cmake/toolchain.json` pins every tool's version (`host`: GCC 15.2.0, Clang 21.1.8, CMake 4.4.4, Doxygen 1.15.0; `device`: `nvcc` 12.9.86, GCC 14.3.0). The CUDA build refuses at configuration a CUDA compiler of another major; the remote runner refuses a host whose tools report other versions | one source for the pins; a toolkit of the wrong major fails at once with a clear message (tests `imce.build.cuda.*`) |
| `CMAKE_CUDA_ARCHITECTURES` | `86`, unchanged | the RTX A6000 is compute capability 8.6 |

Only CUDA 12.9 is supported; there is no compatibility layer for CUDA 13.
The local RTX 3060 no longer runs recorded device tests.

## Verification

- S3.1's presets name exactly the compilers, toolkit, architecture, CMake
  minimum and generator above; a reviewer compares them.
- The CPU CI job prints `gcc --version`, `clang --version` and
  `cmake --version`; the GPU job prints `nvcc --version` and `nvidia-smi`.
  The versions match this record.
- A `.cu` file using a feature from the row on C++20 features fails review.
- Python appears only in `tools/`, `python/` and data export, never in a
  target that the product links.
