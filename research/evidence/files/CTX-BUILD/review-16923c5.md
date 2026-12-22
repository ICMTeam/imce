SUBJECT: fe2132a3978ea5217670757b96a3436c7cce1deb3fcea7ad2fbf1039c9acf88d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. The matching LLVM scanner and step 14 remain intact. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Dependency rediscovery and steps 10–13 remain intact. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path digest identifiers and step 16 remain intact. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Steps 3–7 retain both checks. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Compiler-named presets retain architecture coverage. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. The affected in-tree fixtures remain beneath the pruned directory. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 explicitly limits the labelling obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Analysis uses the configuration and database copies bound to the key. Steps 19–22 exercise both mutations. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. A5 now explicitly distinguishes compiler-named presets from the full-suite CPU presets. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Open. The `/tmp` exceptions are documented, but the revised claim still includes the repository tidy check's separate runtime tree. |

No additional blocking finding arose from the incremental diff.

## Blocking finding

### F10. The revised runtime-tree claim remains broader than the implementation

`research/claims/CLM-BUILD-FAST.yaml:26–28`; `cmake/tests/CMakeLists.txt:57–61`; `cmake/ImceCheckTidy.cmake:84–86,171–174,267–269,302`; `cmake/ImceCheckLayering.cmake:899–905`

The revised claim says that the trees CTX-BUILD's tests create at runtime inside the build tree lie below `<build>/cmake/tests/fixtures`. It correctly accounts for both outside-Git listing cases. However, `imce.build.tidy` creates another runtime directory tree directly beneath the build root.

**Failing scenario.** Run the ordinary `once` suite on the gcc-debug tree with an empty tidy cache, as specified by FAST. The repository tidy test supplies `BUILD=${PROJECT_BINARY_DIR}` without overriding `TIDY_CACHE`. It consequently creates `<build>/imce_tidy_cache/scan`, `<build>/imce_tidy_cache/run` and `<build>/imce_tidy_cache/pass`. The `run` directory contains a generated Ninja project. These directories are outside the fixture subtree and within the layering check's search area.

This contradicts the claim on its normal execution path. It does not establish renewed interference from the listing fixtures or invalidate their F6 fix.

**Fix.** Limit the statement to temporary fixture projects and listing work trees, explicitly distinguishing the repository tidy cache at `<build>/imce_tidy_cache`. Retain the `/tmp` exceptions and existing tests. No cache relocation is necessary to correct the claim.

## Non-blocking observations

- F8's implementation uses the same parsed database entries for key construction and the analysis database, and hashes the copied configuration passed to clang-tidy. The new fixture independently specifies the expected diagnostic and zero cache hits after each mutation and restoration.
- The mutation wrapper checks that its mode marker was consumed. Checking the resulting live file contents as well would make the fixture more robust against an unsuccessful mutation command.
- The recorded EVD-BUILD-REVIEW-86 source digest matches the committed report. Its prior subject and failing verdict are preserved.
- The incremental changes remain within CTX-BUILD's outputs and research records. No existing test was weakened, and no layer or engine-invariant violation was introduced.
- Round 107, the replacement CI dispatch and CTX-OS re-verification remain pending as disclosed. Their pending status did not determine this verdict.

I reviewed the committed diff from `f7c8fb7` through `16923c579980`, its commit message, the generated brief, implementation, tests and available records. I did not build the project or run CTest.

VERDICT: return
