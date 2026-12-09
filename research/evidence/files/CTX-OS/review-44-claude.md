SUBJECT: f324348a6f3f60948c5a5b04bfb3f4e04003ad9a4bdb3704240bf56e7823d037

**Review of CTX-OS, ca67513..9ddf4b8: the interrupted-gate follow-up after first glue (implementer: Codex)**

**Scope.** Code changed only in `.claude/skills/imce-dev` and `tests/os`, both in `outputs.paths`. The other changes are the node's own records: claims, evidence, lifecycle, run log and the generated status page. `tools/imce_os` is unchanged, with the same hash (`171335…`) in TESTS-46, TESTS-47 and VALIDATE-45. The follow-up is its own commit after first glue, and the node was reopened through `reverify`. Status shows 0/60 glued and CTX-OS back on the critical path, which is honest.

**Tests.** Nothing was removed or loosened, and both runs report 191 tests. The new `test_gate_resume.py` was red first: TESTS-46 ran the old skill (`3433da…`) and failed all 7 subtests. TESTS-47 is green on the new skill (`75f7aa…`) with the same command, the same tools and the same test hashes. That is a valid resolution of the failure in its own configuration. The expected branch→action pairs are written by hand, so they do not depend on the table. The test only checks the routing table, not the prose procedures, which is acceptable for a document output. Using `fnmatchcase` makes `ctx/gate-m1` (the CTX-GATE-M1 node) and `ctx/gate-M1-…` (a gate run) separate only by letter case. That works but is fragile.

**Layers and engine invariants.** No engine or layered code is touched, so they do not apply.

**A1.** `validate-45` at 0125d80 records `OK 60 contexts … 27 modules`. The validator is unchanged since the reviewed version. Met.

**A2.** TESTS-47 passes with 191 tests and no unexpected skips. The refusal tests are unchanged. Met.

**A3.** CI-3 binds the `ci.yml` hash and records two runs on head 0125d80: run 13 (`push`) and run 14 (`pull_request`). Both finished with `success`, and every step succeeded: validation, shell syntax, OS tests, overlap checks and the stale-claim report. The tip after 0125d80 adds only records, so the result holds. Met.

**Follow-up trace.**
- **M5.** `ctx/gate-M5-<date>` routes to `gate` and `ctx/gate-repair-M5-<date>` routes to `gate-repair`. The gate ID comes from the branch name, and the M5 history check is repeated on the merged tip. Correct.
- **Partial runs.** Unpinned partial output from the attempt is moved out of the evidence directory, recorded results are kept, and the full suite reruns with a new begin token. This is consistent with the unpinned-result refusals.
- **Recorded receipts.** A passing receipt is checked against `cover`. A failing receipt is integrated and leads to `gate-repair`. The reservation is released only after the new whole-tree result is integrated. Correct.
- **Legacy `ctx/gate-repair-<date>`.** The gate is recovered from the run log or from `next --json` at the reservation commit. Other lanes still cannot map such a branch to a gate ID for `--taken`. No gate has run yet, so no such branch can exist; this is minor.
- **Defect: date-only main repair `ctx/repair-<date>`.** This is the branch under review. It matches `ctx/*` and routes to `resume`, which says "continue the reserved node at step 3". The branch name gives no node, and nothing says how to recover it (for example from the branch's `reverify`/`status:active` run-log event). Step 2 has the same gap: other lanes map `ctx/repair-2026-12-09` to no real context ID. CTX-OS is therefore not excluded through `--taken`, and `docs/STATUS.md` already offers `resume CTX-OS` as the next item, so a second lane would pick up the same node. The gap existed before, but this follow-up's purpose is to make interrupted reservations resume and exclude correctly, and it is exposed on this very branch.

**Requested fix.** Add a `ctx/repair-*` row, or extend `resume`, that recovers the reopened node from the run log events of the branch. Use the same mapping in step 2 for `--taken`. Add test cases for `ctx/repair-<date>`. Then re-record the evidence and request a new review.

VERDICT: return
