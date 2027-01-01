SUBJECT: abfdcb5171b7f858816a44d9767a3caa2d96390c86b84217d8e93e65b54b5265

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| EVD-EXEC-REVIEW-17 | No previous findings. The review accepted all three claims. |
| F1 — A1 requires the retired GPU | Open, blocking |
| F2 — ADR claim contradicts the current PLAN | Open, blocking |
| F3 — Device evidence retention is overstated | Open, blocking |

## Blocking findings

**F1 — `research/contexts/CTX-EXEC-MODEL.yaml:18–19`**

A1 explicitly requires the device run log on the RTX 3060. The question at lines 9–10 also specifies nvcc 13.3 and the RTX 3060.

Even if all planned tests pass on the RTX A6000 with CUDA 12.9, that result cannot establish A1 as written. EVD-EXEC-DEVICE-9 establishes the historical run, but its tested content and claim specification are stale.

Fix both the question and A1 before freezing them. Require the pinned CUDA toolchain and the GPU identified by the recorded device run, retaining the requirement for device evidence.

**F2 — `research/claims/CLM-EXEC-ADR.yaml:16–17` and `docs/decisions/0012-hybrid-execution.md:121–122`**

Both say the current PLAN has no layer rule for device code. `docs/PLAN.md:123–126` now explicitly restricts vendor-library calls to foundation and cites ADR 0012.

The assertion is false on the committed tree independently of any test outcome.

Fix both passages to acknowledge PLAN’s foundation-only vendor-library rule and identify OS binding rule 6 as the fuller execution-layer rule.

**F3 — `research/claims/CLM-EXEC-PROTOTYPE.yaml:12–17,32–33`**

The claim attributes the header and verbose build to the device record, says the record names the GPU, and promises that the device run log is kept as evidence.

The remote runner writes those details into the raw log. However, `tools/imce_os/ops.py:817–824` records only the source path, digest, size and excerpt. `tools/imce_os/model.py:188–201` selects the last 20 result-bearing lines. The planned verbose 18-test run will displace the header and compilation commands from that excerpt. Under the raw-output rules in `docs/OS.md`, the underlying log may subsequently be deleted.

Consequently, a passing device record made with the planned command alone need not identify the GPU or preserve the claimed header and verbose compilation details.

Fix the wording to distinguish the runner’s raw log from the retained evidence record. Record the observed GPU and toolchain explicitly in the device configuration or command metadata, and describe the retained evidence as the record binding the raw output by digest, size and excerpt. Apply the same retention terminology to A1.

## Non-blocking wording remarks

- **ADR historical evidence.** `docs/decisions/0012-hybrid-execution.md:101,103,141–142` names `cpu-debug`, CUDA 13.3, GCC 15 and the RTX 3060. These remain valid descriptions of the original decision evidence. Label them explicitly as historical and distinguish the current re-verification environment. The accepted option, decision items 1–3 and parity scope do not depend on those versions.
- **ADR claim.** At `research/claims/CLM-EXEC-ADR.yaml:10–15`, distinguish the original prototype evidence from subsequent re-verification. The phrase “re-verified on this branch” is also unnecessarily branch-dependent.
- **Interface metadata.** `research/interfaces/execution.json:40–45` retains the original CUDA 13.3/GCC 15/RTX 3060 toolchain. A3 and its claim do not depend on these fields. Identify them as historical if retained.
- **Interface claim.** `research/claims/CLM-EXEC-INTERFACE.yaml:12–14` could distinguish the declared `parity_required` value from the checks performed by `interface_matches`. The overlap checks enforce that value. The interface probe itself checks the named exports and location rule.
- **CPU wording.** `research/claims/CLM-EXEC-PROTOTYPE.yaml:11` would be clearer as “without using a CUDA toolkit,” since the shared test host also supports CUDA.
- **Device wording.** Lines 15–17 should say “upper-layer” and specify that `--require-device` applies to the prototype executable. The other 17 standalone tests are CMake checks.

## Remaining review

The planned CPU presets select the prototype suite. The standalone build defaults to architecture 86, compiles all four translation units with nvcc and registers the required-device argument on the executable. The proposed host compiler and compatibility flag agree with the pinned toolchain and CUDA build policy.

The independent exact oracles, explicit fences and copies, rejection tests, vendor-code fixtures and interface mutation tests remain intact. No test was weakened. Commit `05cf15f` changes only the node’s claim and its CMake usage comment. I found no new layer or engine-invariant violation.

This is a pre-run review. CTX-BUILD remains active, and fresh CPU and device records are still required. I did not build the project or run ctest.

VERDICT: return
