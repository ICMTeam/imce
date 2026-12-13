SUBJECT: fc320c0756da1b0d3ed0def7e9bb93ef6a6f51630945c520e9fd572729056743

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Only records changed from `546fd3d` through `143d849`. The requested code and workflow diff is empty. The only change to a claim statement is accurate. `check_includes.py` scans `tests/<layer>` when present, and all four directories are absent from this tree.

GCC-11 passed 227/227 tests. Each of the four CI-11 jobs passed 224/224. All five runs passed the same 25 architecture tests, including the repository include check, upward fixtures, control, four consumers, five consumer mutants and `judge_parsing`. CTest reports `judge_parsing` as one pass. Its committed runner contains 57 cases and fails on any failure or skip.

The claims cite only GCC-11 and CI-11. Both records cover every declared input of the claims they support. Their source hashes, tested-input hashes, claim specifications and prerequisite manifest match. The committed workflow triggers and the four unfiltered Test steps in manual dispatch `49108173878` at `40f3d8e` support amended A3.

VERDICT: accept
