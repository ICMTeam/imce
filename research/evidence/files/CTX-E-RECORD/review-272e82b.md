SUBJECT: 90be494dc194a6df1cdd895dea5b1466681616e899974fd1e2f6cff09647fc5c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

The previous blocking finding is resolved. `engine/record/tests/replay_test.cc:923–926,951–958` now checks that fractional `coarse_steps` written with `.0` is refused with `kEncoding` and `/run/attempts/0/coarse_steps: integer literal`. The existing exponent and nonintegral cases remain intact.

Both claims match their tests under the lead decision of 2026-12-22. No new defect, weakened test, scope violation or unsound review record found.

Read-only review. No build or tests were run.

VERDICT: accept
