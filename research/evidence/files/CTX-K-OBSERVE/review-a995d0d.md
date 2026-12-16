SUBJECT: a6cffa03506a52e7cf9cd23aed99d741f4eff067f5382b33e4833827e64fa0b5

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Review 3’s blocking finding is resolved. The revised claim correctly distinguishes lossless scaling at \(k=0\) from rounding in compensated summation. The product-rounding correction is sound.

A1 has independent references. No implementation changes, weakened tests, scope violations or binding-rule violations found.

**Non-blocking**

- `norm.h:247–249` — Qualify the product’s lower bound of \(1/4\) with “for a nonzero sum.” Exact cancellation produces zero and is handled correctly.

Read-only review. Configuration evidence remains pending.

VERDICT: accept
