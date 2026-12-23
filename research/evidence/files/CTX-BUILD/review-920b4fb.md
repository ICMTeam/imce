SUBJECT: 6e01f9a241baf9fcc45e70ad11fb60d22e4c348d9436f47edf5680adadfb4350

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. LLVM dependency scanning remains intact. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Dependency rediscovery and regression coverage remain intact. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path digest identifiers remain intact. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Both assertions remain intact. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Preset filters are unchanged. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. The additional configuration also uses the excluded fixture directory. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 limits this obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Snapshot implementation and mutation coverage remain intact. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. Acceptance text and preset filters remain consistent. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The corrected qualification remains intact. |
| F11. Historical failures remain unresolved under the binding evidence rules | Fixed in the reviewed content. The successor declaration is corrected. Recording and validating the replacement results remain pending. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. The effective processor default and an independent one-job regression case are implemented. |

**New blocking findings:** None.

## Verification of the repairs

### F11 — CI successor

`research/claims/CLM-BUILD-CHECKS.yaml:38–47` now names `EVD-BUILD-CI-109` and explains the replacement workflow, including all four compiler configurations and the once job.

I checked the original CI-6 failure record and diagnostic, the current build workflow, and the registration of `imce.build.tidy.fixture_fails.header`. The replacement workflow exercises the original failing fixture through the once preset.

The difference between `0e723ab` and `920b4fbab3eb` consists solely of the retirement declaration and the BUILD run-log note. Neither changes the tested implementation or the claim specification computed by `tools/imce_os/ops.py:241–256`. The retirement declaration itself is correctly bound into the new review subject at lines 287–290.

Consequently, a qualifying passing result from the designated workflow can discharge CI-6 without another change to this review subject.

### F12 — One-job configuration

`cmake/tests/ImceTidyJobs.cmake:305–320` initializes the effective processor count to one and overrides it when CTest supplies the property. The exact comparison against the cached limit and the requirement for exactly one matching `-DJOBS` argument are preserved.

Lines 333–351 configure a separate tree with the independently specified limit `1`, remove the relevant environment overrides, and exercise the same configured-tree assertions. Lines 327–330 additionally require the cache to contain the expected value.

This covers the previous failure scenario. An omitted processor property still fails for a cached limit greater than one. A missing, duplicated or incorrect jobs argument also still fails. I found no weakening of the existing checks.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Existing coverage retained. The one-job regression in the once suite is addressed. |
| A2 — Layer targets and discovery | No regression identified. |
| A3 — CI and policy enforcement | The declared replacement workflow covers the original CI obligation. Existing negative fixtures and controls remain intact. |
| A4 — Attribution | Vendored-copy and NOTICE checks remain intact. |
| A5 — Timing, caching and suite selection | The jobs regression now has an independent expected value. Existing concurrency, caching and suite-selection coverage is preserved. Timing results remain pending. |

The BUILD-specific changes are confined to its test script and research records. The additional foundation modules and operating-system changes entered through the merge from `origin/main`. I found no layer violation, engine-invariant regression or unauthorized output change attributable to this repair.

## Non-blocking observations

- `EVD-BUILD-CI-109` and the round-109 local results are absent from the reviewed commit. This acceptance covers the content and successor selection. The outstanding results must still satisfy the current-content, prerequisite, claim-support and path-coverage requirements before sealing and gluing. I have not independently established their outcomes.
- The implementation note in `research/runs/CTX-BUILD.jsonl:37` addresses the previous observation concerning configuration-time environment handling and identifies the source of the refinement.

I reviewed `8082712..920b4fbab3eb`, the commit messages, generated brief, applicable rules, implementation, tests and relevant evidence records. The generated subject matches the requested digest. I did not build the project or run CTest.

VERDICT: accept
