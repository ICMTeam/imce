SUBJECT: f4ec52bb483ad65697a5872ee6ec930ac6b010c08b5c701fc97ae26c11b2349d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**No blocking findings.** Both Review 7 findings are fixed. The new positive below-tie case correctly expects +0. The bitwise comparisons cover every hand-worked and random increment, including signed zeros, while retaining the step assertions. The revised ORDERS claim matches the coverage.

A1–A4, independent expectations, reference hashes, scope and layer dependencies remain consistent. No test was weakened.

**Non-blocking:** The full compiler and configuration matrix remains unverified pending recorded evidence. No configuration, builds or tests were run in this review.

VERDICT: accept
