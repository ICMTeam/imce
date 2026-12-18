SUBJECT: c1a6d1425478b0a3fb26bc31d82b88d1aa40020f075d3eaf7aa76c8787f0292b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking**

1. `research/claims/CLM-REFB-MODEL.yaml:10–11` — The signed mean difference at ε=1/4 is −0.659174%, whereas the claim says +0.66%. The implementation correctly uses the magnitude. Write `|∫u_ε−∫u_0|` in the claim and `reference_b.py:19`.
2. `benchmarks/references/B/reference_b.py:299,398–399,420–422` — The boundary and refinement checks trust stored summaries. Add `2e-14` to the stored ε=1/4 solution at x=1/2 and refresh the hashes. Recompute accepts the `2.77e-13` relative difference, the pointwise maximum remains unchanged, and both checks pass despite violating their claimed tolerances. Recalculate both checks directly from the stored arrays and independent coarse computation.
3. `research/claims/CLM-REFB-FLUX.yaml:16` — Recompute promises relative `1e-12`, but `reference_b.py:299` also accepts absolute `1e-17`. Changing a zero flux-constant allowance to `5e-18` and refreshing hashes passes. State the mixed tolerance explicitly or enforce the claimed relative tolerance.
4. `research/claims/CLM-REFB-FLUX.yaml:17` — The interface does not state all the claimed facts, including boundary and recovered-flux tolerances. Its checker also accepts any syntactically valid directory digest (`reference_b.py:465–471`). Narrow the claim to the exported fields and explicitly assign digest verification to the overlaps.

**Non-blocking**

The reference check passed. Independent Fourier evaluation confirmed the finite-scale solutions, means and observed orders. The period coverage, Richardson flux calculation, order bounds, directory digest, independence and change scope are sound. The refinement difference is an empirical allowance, not a rigorous error bound.

All 12 mutation cases require their named failures on inspection. I could not rerun them because the read-only sandbox denied temporary-directory creation and the escalation request failed.

VERDICT: return
