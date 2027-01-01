SUBJECT: a9b71631214d5a5434e8c5f554ab09c23a4fe1a1887753044d932550e93b6d6b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| Previous review EVD-FCORE-REVIEW-10 | No findings to resolve |
| F1 — CLM-FCORE-DOCS incorrectly describes current CI | Open, blocking |

## Blocking findings

**F1 — `research/claims/CLM-FCORE-DOCS.yaml:21–24`**

The claim states that CI does not install Doxygen and runs documentation tests only when its image provides it. This became false since the previous review.

**Failing scenario.** On a clean CI image without Doxygen, `.github/workflows/build.yml:46–47,75–76` explicitly installs it. `cmake/presets/base.json:17` requires it, and the `once` job runs the documentation tests through `CMakePresets.json:70–79`.

**Fix.** Update the claim to describe the current CI installation, mandatory configuration and documentation test selection. Remove the obsolete explanation about deferring that work. Update the corresponding comment at `foundation/core/CMakeLists.txt:19–21`.

## Remaining review

- **A1:** The allocation replacements cover the replaceable scalar, array, aligned, sized and nothrow forms. Allocation and deallocation use compatible allocator families. The five existing assertions remain intact, with explicit, reason-bearing skips under the configured standalone LSan and TSan presets.
- **A2:** Public headers, documentation checks and negative fixtures are unchanged. F1 concerns the claim's description of CI.
- The two allocation-related commits remain within node ownership. No new layer or engine-invariant violation was found.
- Replacement CPU and device evidence remains deferred to Phase 2 as instructed. I did not treat the earlier records as evidence for the revised allocation binary.

No build or ctest was run.

VERDICT: return
