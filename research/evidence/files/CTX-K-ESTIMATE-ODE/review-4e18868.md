SUBJECT: 643899c48c65ae99a9b2dbe64dd0baab486dae41dbbc7a877f472af71c766703

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

Let δ = `denorm_min()`.

1. `kernels/estimate/include/imce/kernels/estimate/step_doubling.h:344–354` — The correction misses exact ties displaced by product rounding. With `d = 0x1.8000000000002p-1022`, `s = 0.75`, `p = 2`, the exact estimate is `(3 × 2^49 + 0.5)δ`. Nearest-even gives `3 × 2^49 δ`, but the rounded quotient scales to `(3 × 2^49 + 0.75)δ`, selecting the odd neighbour. Compare the exact product against the scaled rounding boundary, including equality, and add this regression.

2. `step_doubling.h:347–350` — With `s = d = δ` and `p = 2`, the quotient remainder is nonzero and the combined exponent is −2146. Computing `half_spacing` overflows to infinity (`2^1071`), contradicting `research/claims/CLM-ESTIMATE-OBSERVATION.yaml:8`. Return zero before scaling when the combined exponent is at most −1075. Add a regression checking that no overflow is raised.

**Non-blocking**

All three specific review-2 counterexamples are addressed. The frozen data independently reproduce the effectivity statistics and decision counts, including 222/30/0/2. Scope, dependencies and test strength are satisfactory. Compiler-matrix evidence remains pending. No configuration, builds or tests were run.

VERDICT: return
