SUBJECT: 833fc0a7fad3d567162316e29119a25ffa012da4dba9a69939dc7298b5bbdbea

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

All three blocking findings are fixed.

1. A1 now matches the tested effectivity limits, maximum location and algebraic dominance.
2. The denominator guard prevents the negative flux bound. The regression exercises the reported underflow and requires `kNumerical`.
3. Refusal tests compare all claimed output fields and seven seeded work counters, including exactly one residual charged on algebraic numerical failure.

No new blocking defect, weakened test or unsound review record found. Both proposed claims match the reviewed checks. The four-configuration evidence round remains pending.

Read-only review of `78b6a7d`. No builds, configuration or tests run.

VERDICT: accept
