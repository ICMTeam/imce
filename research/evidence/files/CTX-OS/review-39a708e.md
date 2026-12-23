SUBJECT: 13887f5a6f4d6e9c1ec09b729b2b82c253232ef6db64cb26ce9054783d7c664d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Open — legacy receipts still lack a soundness check |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Open — creating an untracked target still changes the digest |
| F7. Legacy reviews after reruns | Open — replacing cited results still invalidates reviews |
| F8. Integration evidence freshness | Fixed for the previous counterexample. See F11 and F14 |
| F9. Independent compatibility expectations | Open — the legacy subject still uses production digest functions |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | New |
| F12. Export views conceal missing inputs | New |
| F13. Legacy subject reconstruction truncates valid candidates | New |
| F14. Integration freshness tests conflate rejection reasons | New |
| F15. New review-subject behavior lacks the claimed regression coverage | New |

## Blocking findings

### F4 — Historical gate receipts establish lifecycle status alone

`tools/imce_os/ops.py:1475–1485`

New receipts correctly check `context_health()` before granting membership. The legacy fallback checks only `status == "glued"`.

**Failing scenario.** Glue CTX-CORE, change its output while leaving its lifecycle glued, and commit that unsound state. Record a passing M0 receipt in the earlier format. Repair CTX-CORE afterwards without changing membership. `_members_at()` accepts the historical lifecycle, and the old receipt latches M0 despite having run against an unsound member.

This contradicts the amended `CLM-OS-REFUSALS` qualification concerning members that were not glued and sound.

**Fix.** Establish historical member health against the recorded commit, including the relevant manifests, outputs, claims, evidence and prerequisites. Refuse the legacy latch when that cannot be established. Add a regression for a glued member with changed output at the receipt commit.

### F6 — Creating an untracked link target changes the whole-tree digest

`tools/imce_os/model.py:411–427`, `tests/os/test_repair.py:631–644`

The recursive tracked-only propagation fixes the directory-descendant counterexample. The additional treatment of untracked targets still distinguishes absence from untracked presence.

**Failing scenario.** Commit a dangling symbolic link `one -> data/b.txt`. Take the gate digest, then create untracked `data/b.txt`. The first digest includes `untraversable:ENOENT`. The second includes the resolved route and `untracked`. The digest changes.

The new test makes `b.txt` untracked before taking its baseline. It tests editing an existing untracked target, leaving creation and removal uncovered.

**Fix.** Resolve tracked-only link routes using the tracked namespace consistently. An untracked target or intermediate component must have the same effect as its absence. Test creation, modification and deletion independently, retaining the separate `gate begin` refusal.

### F7 — Historical review material is reconstructed from today's citations

`tools/imce_os/ops.py:321–334`, `tests/os/test_repair.py:459–470`

Filtering results by `recorded_at` repairs the append-only example. The historical material still comes from the current claim's evidence list.

**Failing scenario.** Replace the cited non-review results of an accepted legacy review with equivalent passing reruns on unchanged content. Retain the original evidence records. The timestamp filter removes the replacement citations, and the original citations are absent from the current claim. Paths tested only by those results disappear from the reconstructed material.

I reproduced this in memory against `EVD-FCORE-REVIEW-10`. Appending a rerun preserved its accepted subject. Replacing the cited results with equivalent later records rejected it. The original material included `foundation` in addition to the declared `foundation/core`.

A rerun recorded in the same second as the review also defeats the timestamp cutoff. `now()` has one-second resolution at `ops.py:571`.

**Fix.** Recover the historical claim citations and result set associated with the reviewed commit, verify the original subject against them, and compare the reviewed material with current content. Test replacement as well as appending and simultaneous timestamps.

### F9 — The legacy subject expectation remains partly self-derived

`tests/os/test_repair.py:94–120`

The independently written structural hash and fingerprint improve this fixture. The expected legacy subject still calls `ops.claim_spec()` and `ops.owned_hash()` for its nested digests.

**Failing scenario.** A regression that omits an acceptance-text field from the production claim specification, or incorrectly excludes a material file from the production ownership hash, affects both the fixture's supposed historical subject and the reconstruction under test. The compatibility assertions can pass despite breaking earlier records.

**Fix.** Pin the fixture's historical specification and material digests independently, or calculate them directly from the fixture's known fields and bytes. A pinned pre-repair subject with the corresponding fixture records also satisfies the independence requirement.

The separate assertions for rejection of the glue hash, seal and review after a changed question are now present.

### F11 — An exporting parent can erase its extension's tested content

`tools/imce_os/ops.py:97–119,174–205,405–410,964–968`

`_exporting_owner()` selects another context whenever its output contains the requested path. It does not account for the requesting node's ownership of a nested output. `_export_view()` then hashes only entries beneath the requested path, using the exporting parent's ownership rules.

**Failing scenario.** Extend the integration fixture so CTX-CORE owns `core` and declares `exports: [core]`. CTX-TIME owns `core/time` and tests both `core` and `core/time`.

- For `core/time`, the selected export entries are empty.
- For `core`, the owner's hash excludes `core/time` because it is a later node's output.

Change `core/time/api.json` after the test. Both tested hashes remain unchanged. The earlier test can survive sealing and satisfy the integration check after a new review, although it never exercised the changed extension.

I confirmed the ownership selection in memory using the repository's analogous CTX-BUILD and CTX-F-CORE paths.

**Fix.** Preserve the requesting node's own content in tested hashes, including its contribution to aggregate paths. Apply export narrowing only to the appropriate prerequisite-owned portion. Add regressions for a changed extension beneath both a directory export and a narrower declared export, checking sealing, staleness and integration independently.

### F12 — Missing declared claim inputs receive ordinary export hashes

`tools/imce_os/ops.py:97–119,936–944`

The export-view branch returns a canonical digest even when the named path does not exist. This bypasses the `ABSENT` check in `seal_claim()`.

**Failing scenario.** A CTX-BUILD claim declares and tests `tests/os/no-such-file`, beneath CTX-OS's output directory. CTX-OS declares exports elsewhere. The path has no exported entries.

I checked this against the loaded repository state. `owned_hash()` returned `None`, while `tested_hash()` returned an ordinary SHA-256 digest. The seal's missing-input check cannot recognize that absence. Creating the file also leaves the empty export view unchanged.

**Fix.** Preserve verified absence before applying export narrowing. Restrict narrowed views to paths with applicable exports, and retain ordinary ownership hashing for explicitly named paths outside those exports. Test missing declared inputs and verified-absence results separately.

### F13 — The 64-combination limit silently discards valid historical subjects

`tools/imce_os/ops.py:122–131,338–347`

`_legacy_subject()` examines only the first 64 combinations of candidate material hashes. Neither the compatibility rules nor the claim declares this limit.

**Failing scenario.** A legacy review names seven exported Markdown files. Each now has a different preface and the same exported section as before. Each file has at least two eligible whole-content hashes. The Cartesian product contains at least 128 combinations. The combination containing the original versions of every file can fall beyond the first 64 and is rejected.

Generating both executable and non-executable candidates for every historical blob increases the number of combinations further, including modes that may never have been committed.

**Fix.** Recover the actual historical material from the reviewed commit and verify its exported sections against the current ones. Avoid enumerating arbitrary combinations and silently truncating the search. Add a regression exceeding 64 combinations.

### F14 — The stale-prerequisite integration test can pass without checking prerequisites

`tests/os/test_repair.py:706–729`

The stale-export test edits the evidence record after sealing the claim. The claim fingerprint includes that entire evidence record, so this edit independently makes the claim stale. `integration_problems()` rejects it at `ops.py:186–188` before reaching `inputs_current()`.

**Failing scenario.** Remove the `inputs_current()` condition from `integration_problems()`. The new stale-export test still passes. Likewise, the obsolete-specification case combines a proposed claim with a changed statement, so the proposed status alone suffices to reject it.

These tests do not independently establish the freshness checks they describe.

**Fix.** Construct a verified claim with an otherwise valid seal and a genuine obsolete prerequisite binding, preferably by changing and re-gluing the prerequisite without editing the old evidence. Assert that the claim passes the preceding checks before testing rejection. Separate proposed status, stale claim, obsolete specification and obsolete prerequisite cases.

### F15 — The new P2 tests do not exercise v2 review material as claimed

`tests/os/test_repair.py:285–312`, `tests/os/test_imce_os.py:182–215`

The fixture declares only `inputs: [time]` for CTX-TIME. Passing `tested=["time", "docs/OS.md"]` adds the file to test evidence, but `review_subject()` at `ops.py:279–286` uses declared claim inputs exclusively.

**Failing scenario.** Restore the previous `owned_hash()` calculation for v2 review material at `ops.py:286`. The new test still passes because `docs/OS.md` never enters that material. The other new test explicitly exercises a legacy subject.

The tests therefore do not establish the reported v2 review-subject change. They also do not exercise a legacy whole-file tested hash through `tested_matches()` after an outside-section edit.

**Fix.** Declare `docs/OS.md` as a consumer claim input before producing both test and review evidence. Assert equality of the v2 subject across a preface change and inequality across a binding-section change. Add an independently constructed legacy tested-input hash and seal to exercise the compatibility path directly.

## Non-blocking observations

- The simultaneous-review tie-break, re-glue skill wording and scheduling qualification are corrected.
- `.github/workflows/ci.yml:83–89` scans the working-tree status page before staging. The binding rule specifies scanning the staged change last. The current `grep -nE` also prints a matching line into CI logs. Stage first and scan without printing possible secret material.
- `tests/os/test_imce_os.py:1961–1968` now uses an M0 pass that cannot latch. A second case with a genuinely eligible earlier-gate pass would preserve the original release-failure isolation coverage.
- `research/runs/CTX-PORTMAP.jsonl` is outside CTX-OS's own records. Its single entry documents the separate reopen reason without changing that node's implementation or evidence. I found no engine, layer or numerical-invariant change.

## Acceptance and records

| Item | Assessment |
|---|---|
| A1 | Independently checked all 33 baseline modules against 145 contexts. Every baseline module has an assignment. The loaded research state validates. |
| A2 | The recorded suite passed, but the blocking findings prevent accepting the expanded refusal and compatibility claim. |
| A3 | The committed workflow retains the required triggers, validation, OS tests, overlap checks and stale-claim report. The status-page job remains limited to pushes to main. |

The brief's subject matches the requested digest at `39a708edb2ff`. The requested range contains the run-log commit `66c1056` and repair commit `39a708e`.

The source hash of `EVD-OS-REVIEW-66` matches its committed report. I also inspected the newly available, uncommitted `EVD-OS-TESTS-69` and `EVD-OS-VALIDATE-65` records. Both name the reviewed HEAD, and their source hashes, tested-input hashes and claim specifications match. The test log reports 263 passing tests in 40.653 seconds. The validation log reports success. These records are outside the committed review range.

I did not build the project, run ctest or rerun the OS suite. I used read-only inspection and in-memory checks for the compatibility and ownership counterexamples.

VERDICT: return
