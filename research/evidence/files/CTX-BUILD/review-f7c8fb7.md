SUBJECT: c63a0fdcbc3f433d14a3c2d272f140c1ccc8d9cfd374d402d54701e7d63632d6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. Dependency discovery now uses the matching LLVM scanner. Step 14 exercises a Clang-only header in a GCC build. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Dependencies are rediscovered before lookup. Steps 10–13 cover shadowing and `__has_include`. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path maps use SHA-1 identifiers. Step 16 exercises the former collision. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Steps 3–7 repeat the failure and independently mutate and restore the source. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. The compiler-specific presets retain the architecture label, including the repository layering check and link probes. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. The affected in-tree fixtures now live beneath the directory pruned by the layering scan. See F10 for a separate claim discrepancy. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. The documented scope decision and revised A5 limit the labelling obligation to CTX-BUILD's own tests. Other nodes retain their existing coverage. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | New, blocking |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | New, blocking |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | New, blocking |

## Blocking findings

### F8. The second scan can store a pass under obsolete configuration or compile commands

`cmake/ImceCheckTidy.cmake:91–110,160–174,187–193,229–233,278,308–319`

The second scan recomputes dependency paths and content hashes, but reuses the original configuration digest, compile entries and scanner database. Meanwhile, clang-tidy reads the live `.clang-tidy` and the live compilation database through `-p`.

**Failing scenario.** Start an uncached check with the committed configuration and a source containing an implicit integer-to-bool conversion. After the initial hash is taken but before that source's Ninja edge executes, change `.clang-tidy` to disable the offending check. The analysis passes. Both dependency scans produce the same key because the second scan still uses the original configuration digest. Restore the original configuration and rerun. The cached pass suppresses the diagnostic.

A concurrent regeneration of `compile_commands.json` that changes a definition controlling the offending code creates the analogous problem.

This violates A5's cache reuse condition and the configuration and compile-command binding asserted by CLM-BUILD-FAST.

**Fix.** Run analysis against immutable copies of the configuration and compilation database used to construct the key, or re-read and validate both inputs before storing results and discard results when they change. Add a controlled mutation fixture that changes the configuration or compilation database between initial key construction and analysis, then restores it before the next invocation.

### F9. A5's exclusive once-suite requirement contradicts the retained CPU presets

`research/contexts/CTX-BUILD.yaml:40–43`; `CMakePresets.json:114–153`; `research/interfaces/build.json:100`

The revised acceptance item says CTX-BUILD's compiler-independent tests and the Doxygen tests run **only** in the test preset `once`. The retained `cpu-debug` and `cpu-release` test presets inherit the unfiltered base directly. The interface explicitly acknowledges that both run every test.

**Failing scenario.** Select the documented `cpu-debug` tree with `CXX=g++-15` and run its corresponding test preset. It selects `imce.build.format`, `imce.build.tidy`, the listing fixtures and Doxygen tests alongside configuration-dependent tests. Those tests consequently execute outside `once`.

The four compiler-named CPU presets implement the intended partition correctly. The new acceptance wording does not restrict its exclusivity requirement to that partition.

**Fix.** Qualify A5 to state that exclusivity applies to the compiler-named preset matrix and explicitly retain the full-suite compatibility presets, consistent with `build.json`. Alternatively, apply the exclusion filter to the compatibility presets and update the interface. Preserve the existing coverage.

### F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory

`research/claims/CLM-BUILD-FAST.yaml:22–25`; `cmake/tests/CMakeLists.txt:448–464`; `cmake/tests/ImceUnsafeNameTree.cmake:136–156`; `cmake/tests/ImceListingNeighbours.cmake:17–22`

The revised claim states that the trees CTX-BUILD's tests create at runtime lie below `<build>/cmake/tests/fixtures`. Two deliberately retained cases create their trees under `/tmp`.

**Failing scenario.** The ordinary `listing.not_git` case creates `/tmp/imce-not-git.XXXXXX`. Its neighbour control overrides the supplied parent with `/tmp` and creates `/tmp/imce-neighbours.XXXXXX`. Both contradict the claim on their normal successful execution paths.

These exceptions are appropriate because the tests require a location outside the repository. They do not reopen F6's parallel-safety defect. The blocking issue is the false claim as stated.

**Fix.** State that temporary listing and fixture trees **inside the build tree** are confined to the pruned fixture directory, with the outside-Git cases created under `/tmp`. Preserve both tests.

## Non-blocking observations

- The expanded cache fixture uses independently specified diagnostics and cache counts. Its 18-step sequence materially improves coverage.
- The previous review record's source digest matches the committed report. Its failing verdict and subject are preserved.
- The cross-node `CTX-K-ESTIMATE-SPACE` run-log entry records the reported CI failure without changing the owning node's implementation or tests. No engine-invariant or layer violation was introduced by the implementation diff.
- Round 107, the replacement CI dispatch and prerequisite CTX-OS re-verification remain outstanding. I have not treated their pending status as a blocking defect or inferred successful results from the earlier dispatch.

I reviewed the committed incremental diff from `308e14a` through `f7c8fb72b848`, its commit message, the generated brief, implementation, tests and available records. I did not build the project or run CTest.

VERDICT: return
