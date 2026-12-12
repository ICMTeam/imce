# Coding standard

| | |
|---|---|
| Status | Binding. Accepted with [ADR 0002](decisions/0002-toolchain-platforms-conventions.md) on 2026-12-04. |
| Derived from | asc-cpp 1.0.0 at `956a0c9` and MdeCpp at `f6294e9`, read on 4 December 2026 |
| Companion | [DOCUMENTATION_STANDARD.md](DOCUMENTATION_STANDARD.md) |

IMCE follows the Google C++ Style Guide for C++20, with the specifics below.
Both references do the same. Where they agree, IMCE adopts the rule. Where
they differ, section 2 names the choice and why; the lead confirmed those
choices in ADR 0002.

## 1. Sources

| Reference | Files read |
|---|---|
| asc-cpp | `.clang-format`, `.clang-tidy`, `CONTRIBUTING.md`, `AGENTS.md`, `docs/architecture/decisions/0003-namespace-and-source-policy.md`, `0004-error-and-exception-policy.md`, `docs/api/conventions.md`, `include/asc/utilities/timer.h`, `src/utilities/timer.cc`, `tests/utilities/` |
| MdeCpp | `CLAUDE.md`, `CPPLINT.cfg`, `CMakeLists.txt`, `config/config.h`, `odeint/imex.h`, `generic/core/error.h`, `generic/core/error.cc`, `tests/common/common.h`, `tests/odeint/unit_test_odeint.cc` |

MdeCpp's `CLAUDE.md` names `docs/std.md` as its authoritative style document.
That file is not in the repository at `f6294e9`, so MdeCpp's rules are taken
from `CLAUDE.md`.

## 2. Where the references differ

| Topic | asc-cpp | MdeCpp | IMCE | Why |
|---|---|---|---|---|
| Line length | 80, enforced by clang-format | 100, cpplint | 80 | One formatter, already configured |
| Tools | clang-format and clang-tidy, warnings as errors | cpplint | clang-format and clang-tidy | Enforced in CI rather than by review |
| Recoverable errors | `Status` and `Result<T>`; no exceptions in the public API; headers compile with exceptions disabled | `MDECPP_VERIFY` aborts or throws; the build option `MDECPP_USE_EXCEPTION` sets the default and `SetErrorAction` changes it at run time | `Status` and `Result<T>` | L1 is carried over from asc-cpp, and its types come with it |
| Internal namespaces | Name contains `internal`, preferably per file: `internal_dense_view` | `internal` | asc-cpp's form | Avoids collisions across headers |
| Scalar type | Explicit: templates over the element type | Global `real_t` set at build time, `_r` literals | Explicit | A run record must state its precision; a build switch hides it |
| Index types | Named aliases (`index_t`, `extent_t`, `rank_t`) | `int` by default | asc-cpp's aliases | They come with the L1 arrays |
| Include path | `asc/<module>/<file>.h` under `include/` | `<layer>/<file>.h` from the root | `imce/<layer>/<file>.h` under `<layer>/include/` | Layer identity is visible in every include |
| File header | None | Banner with copyright, file, author, e-mail | One SPDX line; no author banner | Neither reference does this: an IMCE addition, see 3.3 |
| Tests | In-house harness, one executable per source file | GoogleTest; new array tests are typed over CPU and GPU memory | Decided in ADR 0003 | Both work; pick one |
| Doc comments | `/** @brief ... */` blocks, checked by Doxygen with zero warnings | `///`, not enforced | asc-cpp's form | See the documentation standard |

## 3. Rules

### 3.1 Language

- C++20, compiler extensions off. No C++23 library features and no C++20
  modules.
- CUDA translation units also compile as C++20 with extensions off, and do
  not use the C++20 features that ADR 0002 lists as unusable in `.cu`
  files.
- Constrain templates with concepts, not SFINAE.
- Mark a function `noexcept` only when it is true, in particular for
  destructors and moves.
- Mark `[[nodiscard]]` every function whose result is an error or a value
  the caller must not drop.

### 3.2 Layout and files

- Each layer is one folder and one target: `foundation`, `kernels`,
  `solvers`, `engine`. Public headers are in `<layer>/include/imce/<layer>/`,
  sources in `<layer>/src/`, tests in `tests/<layer>/`.
- Extensions: `.h` for headers, `.cc` for sources, `.cu` for CUDA
  translation units. File names are `snake_case`. A test of `timer.h` is
  `timer_test.cc`.
- One umbrella header per layer, `imce/<layer>.h`, includes its public
  headers.
- Template definitions stay in their header, or in a header whose name says
  it is internal. No `-inl.h` and no `_impl.h` as a public convention.

### 3.3 File header

- Line 1 is `// SPDX-License-Identifier: Apache-2.0` (`#` in CMake, Python
  and shell; `%` in MATLAB).
- A file copied or adapted from a reference adds, on line 2,
  `// Derived from <repository>@<commit>:<path>`, keeps the original
  copyright line if it had one, and has a notice entry: the copying node
  writes it to `notices/<CTX>.txt` (`docs/OS.md`, binding rule 8).
- No author, date or change history in files. Git holds them.

### 3.4 Naming

| Thing | Form | Example |
|---|---|---|
| Type, class, struct, concept, alias | `PascalCase` | `PhaseSpaceGrid` |
| Template parameter | `PascalCase` | `Scalar` |
| Function that does work | `PascalCase` | `AssembleFlux()` |
| Accessor and mutator | `snake_case` | `size()`, `set_size()` |
| Variable, parameter | `snake_case` | `cell_count` |
| Class data member | `snake_case_` | `cell_count_` |
| Struct data member | `snake_case` | `cell_count` |
| Constant, enumerator | `k` and `PascalCase` | `kUpwind` |
| Macro | `IMCE_UPPER_CASE` | `IMCE_HAS_CUDA` |
| Namespace | `lower_case` | `imce` |
| CMake function | `imce_snake_case` | `imce_add_layer` |
| CMake target, alias | `imce_<layer>`, `IMCE::<layer>` | `IMCE::kernels` |

Standard-library vocabulary aliases keep their standard spelling
(`value_type`, `index_t`). clang-tidy enforces the mechanical part; whether a
function is an accessor is a review question.

### 3.5 Namespaces

- Every supported public declaration is directly in `namespace imce`. The
  layer is shown by the include path and the target, not by a nested
  namespace.
- Every non-public namespace has `internal` in its name and is specific to
  its file: `imce::internal_kernels_flux`. Internal types never appear in a
  public signature.
- Namespaces are not indented and close with a comment:
  `}  // namespace imce`.
- No `using namespace` in a header.

### 3.6 Headers

- Guards are `#ifndef`, named from the full path:
  `IMCE_KERNELS_FLUX_H_`. No `#pragma once`.
- A public header is self-contained and includes what it uses.
- Include order: the related header; C system headers; C++ standard
  headers; third-party headers; IMCE headers. clang-format regroups them.
- A layer includes only its own headers and those of lower layers
  (OS.md, binding rule 6).
- A header that is neutral about providers contains no header or type of an
  optional SDK. CUDA and vendor headers appear only in `foundation/`.

### 3.7 Formatting and analysis

- clang-format and clang-tidy are pinned to Clang 21, the compiler of
  ADR 0002. Their output differs between major versions.
- `.clang-format` and `.clang-tidy` are adapted from asc-cpp: Google base,
  80 columns, pointer and reference bound to the type, braces always,
  no indentation inside namespaces or for preprocessor directives.
- clang-tidy runs with warnings as errors. A function longer than 80 lines
  fails. Implicit conversions of integers and pointers to `bool` fail.
- A suppression is one line, names the check, and has the reason on the
  line above:

  ```cpp
  // The public enum representation is part of the checkpoint format.
  // NOLINTNEXTLINE(performance-enum-size)
  ```

### 3.8 Errors and contracts

- A failure the caller can cause or must handle is returned: `Status` when
  there is no value, `Result<T>` when there is. Invalid input is reported
  before any output is changed.
- No exception crosses a public interface. Public headers compile with
  exceptions disabled. A constructor that can fail becomes a factory
  function returning `Result<T>`.
- Debug assertions state internal assumptions. A violated precondition that
  the documentation calls a caller contract terminates through one fatal
  path, with no global handler that can be swapped at run time.
- Until package F1 brings `Status` and `Result<T>` from asc-cpp, skeleton
  code that can fail returns `std::optional` or `bool`.

### 3.9 Ownership, memory and devices

- An owning type is move-only unless its documentation says otherwise. A
  view never extends the lifetime of what it views.
- Where data lives (host or device) is part of a type's contract and of
  every function that takes it.
- A call that enqueues device work and returns before it completes says so
  in its name or return type. Success of the enqueue is not completion.
- Kernels are written once against the execution interface of L1 and run on
  CPU and CUDA from the same source (PLAN.md 3.1). No `#ifdef` on the device
  outside `foundation/`.
- No code relies on concurrent CPU and GPU access to managed memory. WSL,
  where the GPU tests run, does not support it (ADR 0002).

### 3.10 Numerical code

- The scalar type is explicit: a template parameter constrained by a
  concept, or `double`. There is no build-time precision switch.
- No fast-math flags. A reordering that changes results is a numerical
  change.
- A numerical change needs: a reference result (exact solution or exported
  MdeMat data), a tolerance with its justification, the edge cases, and
  the same result on CPU and CUDA to a stated tolerance.
- A performance statement gives the hardware, compiler and flags, problem
  size, repetitions, raw timings and the correctness check that ran with
  it. A reference implementation is never presented as an optimised one.

### 3.11 Tests

- Tests mirror the layers: `tests/<layer>/<name>_test.cc`. CTest names are
  `imce.<layer>.<name>`, with `.cuda` appended for a GPU variant, and labels
  for selection (`architecture`, `contracts`, `gpu`).
- One test source serves CPU and CUDA where the code under test does.
- Expected values come from the specification, an exact solution or
  reference data, never from the code under test (OS.md, binding rule 2).
- A tolerance in a test is a named constant with a comment giving its
  origin.
- A failing test is never deleted, weakened, relabelled or suppressed. An
  unexpected skip is a failure.

### 3.12 Build files

- Out-of-source builds only, through the presets.
- Targets carry their own requirements. No directory-wide flags.
- CMake commands are lower-case. Project functions are prefixed `imce_`.
- The vendored policy in `cmake/asc/` is used through its public functions
  and is not edited.

### 3.13 Other languages

- Python (repository tooling, bindings, training): type hints on public
  functions, Google-style docstrings, standard library first. Tooling is
  never linked into the product (ADR 0002).
- MATLAB (export scripts only): the conventions of MdeMat, since the scripts
  call it.
