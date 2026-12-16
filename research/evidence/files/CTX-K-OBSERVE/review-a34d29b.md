SUBJECT: ff5bed5672d29abd7137886ae872374930b68c7f74c0e5afe0e91df036f08770

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

All three review-2 findings and both non-blocking items are fixed. A1 has independent references. No test weakening, scope violation or layer violation found.

**Blocking**

- `norm.h:31–33`, `CLM-OBSERVE-NORMS.yaml:15–17` — The residual-preservation claim is too strong. With \(h=1\) and values \((2^{108},2^{54},1,-2^{108},-2^{54})\), \(k=0\), yet the correction accumulator rounds away the unit and the integral returns zero instead of one. This remains within the stated error bound. Narrow the wording to guarantee that scaling itself discards no bits when \(k=0\).

**Non-blocking**

- `norm.h:245–247` — Multiplying normalized fractions can still round. The normalization prevents intermediate underflow for a nonzero sum.

Read-only code review. Configuration evidence remains pending.

VERDICT: return
