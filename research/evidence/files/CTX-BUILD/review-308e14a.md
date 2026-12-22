SUBJECT: 2870174cf6e7c0326bc879fedabe6565336cf09de076f931b0fb016852f9b9d7

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| REVIEW-84 | No previous adverse findings. The accepted review had no outstanding defects to resolve. |
| F1. GCC dependencies omit headers analysed by clang-tidy | New, blocking |
| F2. A newly shadowing header can reuse a stale pass | New, blocking |
| F3. Cache identifiers conflate distinct paths | New, blocking |
| F4. The cache fixture does not establish failure exclusion or source invalidation | New, blocking |
| F5. The preset filters remove configuration-dependent layering checks | New, blocking |
| F6. Parallel listing fixtures can interfere with the layering check | New, blocking |
| F7. Compiler-independent mutation tests remain outside the once suite | New, blocking |

## Blocking findings

### F1. GCC dependencies omit headers analysed by clang-tidy

`cmake/ImceCheckTidy.cmake:155–175,249–277`

The once preset uses GCC 15 objects. Their Ninja dependency lists describe GCC preprocessing, whereas clang-tidy uses Clang preprocessing.

**Failing scenario.** A compiled source includes `foundation/clang_only.h` under `#ifdef __clang__`. Cache a passing analysis, then introduce an implicit integer-to-bool conversion in that header. GCC never records the header. Even after rebuilding, the source, command, recorded dependencies and cache key can remain identical. The previous pass suppresses the diagnostic.

This violates A5 and CLM-BUILD-FAST on the specified GCC/Clang toolchain.

**Fix.** Obtain dependencies using Clang preprocessing with the analysis command and environment for every compile entry. Disable reuse when dependency coverage cannot be established. Add a Clang-only header mutation fixture.

### F2. A newly shadowing header can reuse a stale pass

`cmake/ImceCheckTidy.cmake:235–277`

Checking the modification times of previously recorded dependencies cannot establish that include resolution is unchanged.

**Failing scenario.** A source includes `"a.h"` from an include directory. Cache its passing analysis. Create a different `a.h` beside the source containing a tidy violation. Neither the source nor the previously resolved header changed. The existing object remains newer than every recorded dependency, but Clang now selects the new header. The old pass is reused.

The same problem arises when a previously absent header becomes available to `__has_include`.

**Fix.** Recompute current include resolution before accepting a cache hit, or conservatively invalidate on changes that can alter resolution. Add a fixture introducing a higher-priority header without rebuilding.

### F3. Cache identifiers conflate distinct paths

`cmake/ImceCheckTidy.cmake:98–99,121–124,171–175,208–214,262–266`

`string(MAKE_C_IDENTIFIER)` is lossy. Distinct filenames such as `a-b.h` and `a_b.h` produce the same identifier. Both are ordinary supported filenames.

**Failing scenario.** Include both headers in one translation unit, with `a-b.h` encountered first. Its digest populates the shared `_sha_` variable. The second header consequently receives the first header's digest. Change only `a_b.h` to introduce a violation, then rebuild. Both paths remain in the dependency list, but their recorded digests can remain unchanged. The cache incorrectly hits. The modification-time and object-dependency maps have analogous collisions.

**Fix.** Use collision-resistant digests of the exact paths as map identifiers throughout, including compilation-database membership. Test two colliding filenames and independently mutate each.

### F4. The cache fixture does not establish failure exclusion or source invalidation

`cmake/tests/ImceTidyCache.cmake:97–124`

Step 3 expects a failure, but step 4 immediately restores the good header. Step 6 also changes inputs before the next invocation. No step repeats an identical failing analysis. The source itself is never changed.

**Failing scenario.** An implementation that stores a reusable result after reporting the first failure can pass this sequence. The fixture also does not independently demonstrate the claimed same-source condition.

**Fix.** Repeat step 3 with identical inputs and require another uncached invocation producing the expected diagnostic. Add a source-only violation and rebuild, require the diagnostic, then restore the source and verify reuse. Retain the existing header, freshness and flag mutations.

### F5. The preset filters remove configuration-dependent layering checks

`CMakePresets.json:129–131,145–148`; `cmake/ImceBuild.cmake:351–354,399–403`; `.github/workflows/build.yml:7–9`

The repository's actual `imce.build.layering` test carries `architecture`. The four link probes also carry that label. Consequently, the new filters exclude them from every compiler-specific preset. Only gcc-debug runs them through once.

**Failing scenario.** Introduce an upward include directory conditional on Release or Clang using a CMake generator expression. The gcc-debug codemodel remains clean. The affected configuration builds successfully if the directory is unused, and its repository layering test never runs. The separate failing fixtures continue passing.

The resolved graph is configuration-dependent. This weakens existing coverage of A2 and contradicts the workflow's statement that layering checks run in every configuration.

**Fix.** Keep the repository codemodel check and configuration-specific link probes in the per-configuration suite. Adjust their labels or selection accordingly. Verify the resulting test membership and add a configuration-conditional violation control.

### F6. Parallel listing fixtures can interfere with the layering check

`cmake/tests/CMakeLists.txt:395–402,455–463`; `cmake/tests/ImceUnsafeNameTree.cmake:255–256,282–290`; `cmake/ImceCheckLayering.cmake:902–911`

The once suite can run the repository layering check concurrently with listing fixtures. Those fixtures create temporary symbolic links and inaccessible directories under `cmake/tests/listing-*`. The layering scan excludes only `cmake/tests/fixtures`.

**Failing scenario.** While `bookkeeping_linked` holds its temporary directory symlink, the layering check's `find` discovers it and rejects it as an unexpected build-tree link. An overlapping unreadable-directory fixture can also make `find` fail. The Ninja wrapper does not serialize these filesystem operations.

This leaves A5's parallel-safety requirement unsatisfied even though the Ninja locking fixture itself exercises genuine mutual exclusion and nested invocation.

**Fix.** Place all transient listing trees, including neighbour fixtures, beneath the existing excluded fixture directory, or give the affected tests and layering check a common CTest resource lock. Exercise overlapping execution explicitly.

### F7. Compiler-independent mutation tests remain outside the once suite

`foundation/prototypes/adr0012/CMakeLists.txt:59–62,119–123`; `CMakePresets.json:129–131`

The ADR 0012 upper-layer source check and its refusal fixtures execute CMake source inspection without using the configured compiler or build type. They carry none of the three once-suite labels. The available gcc-debug-107 log confirms their execution in the per-configuration suite.

**Failing scenario.** Run the four compiler-specific presets and once. These identical source-policy checks execute four times and are absent from once, contrary to A5 and P10.

**Fix.** Assign the compiler-independent checks appropriate once-suite labels through their owning node, with the required re-verification, or provide an equivalent registration mechanism. Preserve per-configuration execution for checks that actually compile probes.

## Non-blocking observations

- The compiler presets, shared dependency-cache setting, Doxygen requirement and compiler-launcher selection are implemented consistently with the proposed policy.
- The lock fixture independently checks event ordering and nested invocation. I found no defect in its stated narrow purpose.
- The narrowed CHECKS claim appropriately separates check implementation from whole-tree compliance. The NOTICE attribution and vendored comparison remain intact.
- The CTX-BUILD implementation commit stays within its declared outputs and shared workflow entry, apart from research bookkeeping. I found no new engine-invariant violation.
- Round 107 and CI-57 were still being recorded during inspection. Their final timings, verdicts and evidence bindings remain unverified. I have not treated their in-progress status as a blocking defect.

I reviewed the committed incremental changes, brief, claims, tests and available records without building the project or running CTest. The cache counterexamples and test-selection defects independently require another implementation round.

VERDICT: return
