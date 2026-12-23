SUBJECT: a4db4b66cbae8e3f15c9dc81723433af61943294c47b3fbaa52b33772baf31bb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. The matching LLVM scanner and step 14 remain intact. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Dependency rediscovery and steps 10–13 remain intact. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path digest identifiers and step 16 remain intact. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Steps 3–7 retain both checks. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Compiler-named presets retain architecture coverage. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. In-tree listing fixtures remain beneath the pruned directory. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 explicitly limits the labelling obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Analysis uses copies bound to the key. Steps 19–22 now also verify both live mutations. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. A5 distinguishes compiler-named presets from full-suite CPU presets. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The narrowed claim accurately distinguishes fixture projects, listing work trees, the `/tmp` exceptions and the repository tidy cache. |

No new blocking findings.

## F10 verification

`research/claims/CLM-BUILD-FAST.yaml:26–30` now agrees with the implementation.

- `cmake/tests/CMakeLists.txt:14–15` establishes the fixture directory beneath `<build>/cmake/tests/fixtures`. The fixture projects and in-tree listing cases use that directory.
- `cmake/tests/ImceUnsafeNameTree.cmake:137–156` and `cmake/tests/ImceListingNeighbours.cmake:18–20` account for the outside-Git cases under `/tmp`.
- `cmake/ImceCheckTidy.cmake:84–86,171–174,267–269,302` places the repository cache, analysis database and generated Ninja file under `<build>/imce_tidy_cache`. Its normal execution creates no symbolic link there.
- `cmake/ImceCheckLayering.cmake:865–866,899–905` prunes the fixture subtree while retaining coverage of the tidy cache.

The previous empty-cache scenario now satisfies the claim. The narrowing preserves A5's parallel-testing requirement.

## Incremental checks

The additions at `cmake/tests/ImceTidyCache.cmake:213–216,233–236` strengthen the mutation fixture. Step 19 requires changed configuration contents, and step 21 requires the injected compiler definition. Both retain the independently specified diagnostic, zero-cache-hit expectation, restoration and subsequent uncached failure. No existing test was weakened.

The recorded EVD-BUILD-REVIEW-87 source digest matches the committed report. Its prior subject, commit and failing verdict are preserved. The run log records both the failure and the narrowing.

The incremental changes remain within CTX-BUILD's outputs and research records. Existing acceptance coverage is preserved. No layer or engine-invariant violation was introduced.

## Non-blocking observations

Round 107, the replacement CI dispatch and CTX-OS re-verification remain pending as disclosed. Their results and freshness require the planned final records review.

I reviewed the committed diff `16923c5..25e53620d3ba`, its commit message, the generated brief, implementation, tests and available records. I did not build the project or run CTest.

VERDICT: accept
