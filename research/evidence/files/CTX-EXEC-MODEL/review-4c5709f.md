SUBJECT: 52390c1d3bdcd0527823db438da45be0a670db78d32c18e073a60e258ed6900b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| EVD-EXEC-REVIEW-17 | No findings. The quoted review accepted all three claims. |
| F1 — Retired GPU and toolkit requirements | Fixed |
| F2 — Incorrect description of PLAN | Fixed |
| F3 — Device evidence retention | Fixed |
| F4 — Device configuration promises the host compiler | New, blocking |
| F5 — A2 attributes the historical decision to the current evidence | New, blocking |

F1–F3 come from the committed `review-05cf15f.md`. All six accompanying non-blocking remarks have been addressed.

## Blocking findings

**F4 — `research/claims/CLM-EXEC-PROTOTYPE.yaml:12–14`**

The phrase “the CUDA toolkit and device host compiler that cmake/toolchain.json pins, as the runner's log header of the cited device run shows and the record's configuration names” attributes both tools to the configuration.

The planned `cuda-12.9-sm86-rtx-a6000` configuration names no host compiler. A successful run with the pinned `g++-14` therefore leaves this assertion false, even though the runner checks the compiler and prints its version.

Fix the phrase to say “the CUDA toolkit and device host compiler pinned by cmake/toolchain.json and identified in the runner's log header”. Keep lines 36–37 specifying what the configuration names. Alternatively, include `gcc-14` in the configuration.

**F5 — `research/contexts/CTX-EXEC-MODEL.yaml:23–25`**

A2 still requires ADR 0012 to be “decided from that evidence”. Its antecedent is now A1’s remote device evidence using the currently pinned toolkit.

The decision was taken on 2026-12-10 using CUDA 13.3 and the RTX 3060. The proposed CUDA 12.9 re-verification cannot have supplied the evidence for that historical decision. The revised ADR claim correctly distinguishes these events, leaving A2 inconsistent with it.

Fix A2 to preserve both obligations, for example:

> ADR 0012 records the decision from the original prototype evidence, Accepted or rejected with an alternative. The current A1 results re-verify the prototypes supporting that decision. The layer rule text reflects the decision.

## Non-blocking wording remarks

- `research/contexts/CTX-EXEC-MODEL.yaml:9–11` — “the GPU selected by the runner on the test host” would be more precise on a multi-GPU host.
- `research/contexts/CTX-EXEC-MODEL.yaml:19–22` and `research/claims/CLM-EXEC-PROTOTYPE.yaml:36–37` — Specify “CUDA toolkit release and GPU model” to match the planned configuration’s precision. The header additionally identifies the compiler build, GPU index and driver.
- `research/claims/CLM-EXEC-PROTOTYPE.yaml:16–18` — “All 18 standalone tests pass, including the prototype executable run with `--require-device` on the recorded GPU” would remove the remaining grammatical ambiguity about which tests execute on the GPU.
- `research/claims/CLM-EXEC-INTERFACE.yaml:12–15` — The new parenthesis correctly limits `interface_matches`. Replacing the following “checks this” with “checks those exports and the location rule” would remove the residual ambiguity about `parity_required`.
- `research/claims/CLM-EXEC-ADR.yaml:10–13` — “Its items 1–3” would read more clearly as “ADR 0012 items 1–3”, since the immediately preceding subject is CLM-EXEC-PROTOTYPE.

## Remaining review

The revised PLAN description agrees with `docs/PLAN.md:123–126` and OS binding rule 6. The historical environment labels agree with the original evidence records. The runner and evidence recorder support the revised distinction between the raw log and retained metadata.

The independent exact oracles, explicit completion and copies, rejection tests, vendor-code fixtures and interface mutation checks remain intact. No test was weakened. The changed paths are within the node’s outputs and records. I found no new layer or engine-invariant violation.

This is a pre-run wording review. CTX-BUILD remains active, and the historical round-9 results cannot establish the revised claim specifications. I did not build the project or run ctest.

VERDICT: return
