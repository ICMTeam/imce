# 0003. Third-party libraries

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-12 |
| Node | CTX-DEPS |
| Supersedes | none |

## Context

v1.0 is built from C++20 and CUDA sources with CMake (ADR 0002). Three
questions about third-party code were left open for this record:

- **Test framework.** asc-cpp uses an in-house harness, MdeCpp uses
  GoogleTest, and `docs/CODING_STANDARD.md` section 2 leaves the choice to
  this record. Array tests are to be typed over CPU and GPU memory.
- **JSON.** `foundation.io` reads and writes JSON: requests, run records,
  method cards, data exports (`docs/architecture/README.md`). Run records
  must read back bit for bit, and the public API of IMCE does not throw
  (`docs/CODING_STANDARD.md` section 2: `Status` and `Result<T>`).
- **Portable layer.** ADR 0012 leaves open whether the device execution
  of L1 uses its own mechanism or a portable layer such as Kokkos or RAJA.

The constraints are fixed elsewhere:

- `docs/OS.md` binding rule 8: no dependency outside
  `docs/dependencies.json`, no build dependency on any `asc-*` or `Mde*`
  repository, and copied code keeps its attribution in the notice
  (`NOTICE` and `notices/`).
- `docs/OS.md` section 2: no Git submodules.
- ADR 0001: Apache-2.0 for everything in `imce`, so every library must
  allow use in an Apache-2.0 work.
- CTX-DEPS excludes libraries without a consumer: a library is adopted only
  when a planned node uses it.

## Options

**Test framework**

- **GoogleTest** 1.18.0 (BSD-3-Clause, released 10 August 2026). Typed and
  value-parameterised tests, death tests and `gtest_discover_tests` for
  CTest. Its headers compile under `nvcc` 13.3 (Verification). Needs
  C++17, which IMCE exceeds. It is a compiled library, built once per
  build tree.
- **In-house harness** (asc-cpp): no dependency, one executable per
  source file. Typed tests over memory spaces, fixtures, filtering and
  CTest discovery would all have to be written and maintained in IMCE.
- **Catch2** 3.16.1 (BSL-1.0). `TEMPLATE_TEST_CASE` covers typed tests;
  version 3 is a compiled library with longer build times than the
  others. Not tried with `nvcc` here.
- **doctest** 2.5.3 (MIT). Header-only and fast to compile;
  `TEST_CASE_TEMPLATE` covers typed tests. It has no death tests (tests
  that a call aborts).

**JSON**

- **nlohmann_json** 3.12.0 (MIT, released 11 April 2025, the latest
  release). Reads and writes, `ordered_json` keeps key order for
  deterministic records, numbers are written as the shortest decimal that
  reads back exactly, and `parse(text, nullptr, false)` reports malformed
  input without an exception. Header-only; compiles under `nvcc` 13.3.
- **In-house writer and reader**: no dependency, but a correct reader
  (Unicode escapes, number edge cases) and a correctly rounded shortest
  number writer are a substantial piece of work to get right.
- **RapidJSON** 1.1.0 (MIT): fast, but its last release is from 2016 and
  current fixes exist only as unreleased commits, which cannot be pinned
  to a release.
- **simdjson** (Apache-2.0): very fast parsing, but it does not write
  JSON, so a second library or a writer would still be needed.
- **Boost.JSON** (BSL-1.0): good, but it brings Boost into the build for
  one component.

**Portable layer**

- **None**: the L1 mechanism of ADR 0012 (`ParallelFor`,
  `ParallelReduce`, `IMCE_HOST_DEVICE`) is IMCE's own. Its prototypes A
  and B already pass on the CPU and on the RTX 3060 with CUDA 13.3
  (CLM-EXEC-PROTOTYPE).
- **Kokkos** (Apache-2.0 with LLVM exception): a mature portable layer,
  but it brings its own memory-space and view model, which would replace
  the one ADR 0012 specifies and `foundation.runtime` and
  `foundation.array` implement, and a large build.
- **RAJA** (BSD-3-Clause): loop abstractions without a data model, which
  IMCE would still have to provide; also a large build (with Umpire and
  Camp).

No Kokkos or RAJA prototype of B was built for this record: ADR 0012's
own mechanism already passes B bit for bit on the target GPU, so a portable
layer would have no consumer.

## Decision

Two libraries are accepted. Each is pinned to one release archive by its
SHA-256 in `docs/dependencies.json` (list `engine`), which is the single
source of the pins: the build reads them from there.

| Library | Version | Licence | Consumer | Alternatives compared |
|---|---|---|---|---|
| GoogleTest | 1.18.0 | BSD-3-Clause | the C++ and CUDA tests of every layer | In-house harness, Catch2 3.16.1, doctest 2.5.3 |
| nlohmann_json | 3.12.0 | MIT | foundation.io | In-house writer and reader, RapidJSON 1.1.0, simdjson, Boost.JSON |

1. **No portable layer.** Device execution uses the own mechanism of ADR
   0012. Kokkos and RAJA are not dependencies.
2. **How a library is fetched.** `cmake/dependencies/ImceDependencies.cmake`
   provides `imce_dependency(<name>)`. It takes the archive from the
   dependency cache (`IMCE_DEPENDENCY_CACHE`, by default
   `.imce/dependencies`, which Git ignores) or downloads it into the cache
   from the pinned URL, and builds it only if its SHA-256 equals the pin.
   With `IMCE_DEPENDENCY_OFFLINE=ON` it never downloads. A cached archive
   with another hash, a `FETCHCONTENT_SOURCE_DIR_<NAME>` override and
   `find_package()` are refused or bypassed, so every build uses exactly
   the pinned archive. The CPU and the CUDA builds use the same function.
3. **GoogleTest is for tests only.** It is built without GoogleMock and
   without install rules, and is never linked into an `IMCE::` library.
4. **nlohmann_json stays behind `foundation.io`.** Its types do not appear
   in public IMCE headers. `foundation.io` parses with exceptions disabled
   (`parse(text, nullptr, false)`) and turns every failure into a
   `Status`, so the public API keeps the no-throw rule. Records are
   written with `ordered_json`.
5. **Third-party headers are system headers.** Their warnings do not fail
   IMCE's `-Werror` build; IMCE's own sources keep every warning.

**How the pins were established.** The SHA-256 of
`googletest-1.18.0.tar.gz` equals the digest GitHub publishes for that
release asset. `json.tar.xz` of nlohmann_json 3.12.0 has a valid OpenPGP
signature (`json.tar.xz.asc`) by the release key of Niels Lohmann,
fingerprint `7971 67AE 41C0 A6D9 232E 4845 7F3C EA63 AE25 1B69`. Both
checks were made on 12 December 2026.

**Not adopted, for lack of a consumer.** A benchmark library (cost is
measured by `foundation.metering`), a command-line parser (the CLI's
grammar is small), a formatting library (`std::format` is available in
GCC 15 and Clang 21), a linear algebra library (`foundation.linalg`
carries over asc-cpp's), a YAML library for C++ (the engine reads JSON
only; PyYAML stays tooling-only) and a web framework (ADR 0013 item 8:
the PC1 service uses the Python standard library). The CUDA toolkit
itself is fixed by ADR 0002 and is not a third-party library here.

**Questions left for the AI provider record** (ADR 0014 item 2): the
licence of the provider's client library or model weights, whether it may
be redistributed with IMCE, what data leaves the machine and how long the
provider keeps it, use of submitted data for training, and the cost cap.
That record owns the choice; this one approves no provider.

## Consequences

- Test nodes write GoogleTest tests. A node that consumes a library calls
  `imce_dependency(<name>)` from its own `CMakeLists.txt` with
  `<repository>/cmake` on `CMAKE_MODULE_PATH` (the IMCE build already puts
  it there).
- A new library, or a new version of one, needs a new record that
  supersedes this one and changes the manifest and this table together;
  `imce.dependencies.manifest` fails while they disagree.
- The first configure on a machine needs the network once; after that,
  and on machines given a copy of the cache, the build is offline.
- Source releases do not contain third-party code: nothing is copied into
  the repository, so `NOTICE`, which lists copied code, gains no entry. A
  binary release that contains nlohmann_json must carry its MIT notice;
  the licence audit of the release (H2) adds it and checks that the pins
  are still the published archives.
- Rows of `docs/decisions/README.md` and the "Decided in ADR 0003" cell
  of `docs/CODING_STANDARD.md` section 2 are owned by no node and are left
  as they are; this record answers them.

## Verification

The tests are a stand-alone project, `cmake/dependencies/tests`, which uses
the module exactly as a consumer does. CPU builds with GCC 15 and Clang
21, and a CUDA 13.3 build in which `nvcc` compiles the consumer test:

- `imce.dependencies.consumer`: both libraries build and link; the
  nlohmann_json header and GoogleTest's own source declare the pinned
  versions; typed tests run; doubles read back bit for bit; malformed
  input is reported without an exception.
- `imce.dependencies.manifest`: this table and `docs/dependencies.json`
  list the same libraries with the same version, licence and consumer, and
  every alternative named in the table is discussed under Options;
  `imce.dependencies.manifest_mutants` shows that the check refuses each
  of a set of altered copies.
- `imce.dependencies.cache`: an offline configure with every proxy
  pointing at a closed port takes every library from the cache; an empty
  cache, a tampered cached archive and a source override are refused; an
  archive whose hash differs from the pin is refused after download and
  not kept.
- `imce.dependencies.tidy` and `imce.dependencies.tidy_mutant` (CPU
  builds): clang-tidy 21 under the repository's `.clang-tidy` accepts the
  consumer test, which the IMCE presets do not compile, and reports a
  seeded violation in it.

## Amendment of 2027-01-01: CUDA 12 (M1 layer end)

The GPU tests move to CUDA 12 on the remote test host (lead decision of
2026-12-28, the user's words "GPU测试需要退化为支持CUDA 12"; ADR 0002 as
amended on the same day). The libraries, their versions, pins and
licences above do not change. The CUDA build of the Verification above is
now a CUDA 12.9 build (host compiler g++-14, sm_86) with the versions
`cmake/toolchain.json` pins; the test project uses the IMCE CUDA
toolchain module (`cmake/cuda`), so it refuses a CUDA compiler of another
major and force-includes the glibc compatibility header. The statements
above that name `nvcc` 13.3 and the RTX 3060 record what was verified on
12 December 2026.
