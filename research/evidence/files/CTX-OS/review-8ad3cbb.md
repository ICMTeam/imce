SUBJECT: 6babcb8aa89d2209c13fff7aa7702c96ebf41b5eb24c1da179c85f7c4dbc97ef

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed — receipts without recorded membership latch nothing |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Open — untracked links into excluded paths still change the digest |
| F7. Legacy reviews after reruns | Open — replacement citations do not consistently require a new review |
| F8. Integration evidence freshness | Fixed |
| F9. Independent compatibility expectations | Fixed — expectations use the pinned pre-repair implementation |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | Fixed |
| F12. Export views conceal missing inputs | Fixed |
| F13. Legacy subject reconstruction truncates valid candidates | Fixed — reconstruction no longer enumerates combinations |
| F14. Integration freshness tests conflate rejection reasons | Fixed for the claimed refusal behavior, with a non-blocking qualification below |
| F15. New review-subject behavior lacks the claimed regression coverage | Fixed |

## Blocking findings

### F6 — Untracked links can still change the whole-tree digest

`tools/imce_os/model.py:399–413`, `tests/os/test_repair.py:727–746`

`_link_digest()` calls `_route_enters()` and performs ordinary filesystem resolution before consulting `_tracked_route()`. Both earlier operations can observe untracked symbolic links.

**Failing scenario**

1. Commit a dangling symbolic link `one -> via`.
2. Take the whole-tree digest.
3. Create an untracked symbolic link `via -> docs/STATUS.md`.
4. Take the digest again.

Initially, the contribution of `one` includes `untraversable:ENOENT`. After creation, `_route_enters()` follows the untracked link into an excluded path and returns early. The contribution now contains only `link:via`.

I reproduced both contributions in memory using the current implementation and its actual gate exclusions. Removing `via` restores the first contribution.

The new regression covers an untracked intermediate link pointing into an ordinary directory. It misses the early exclusion branch. This contradicts `CLM-OS-REFUSALS` and the tracked-only resolution rule in `docs/OS.md:255–259`.

**Fix**

Make tracked-only resolution govern exclusion decisions as well as target hashing. An untracked route component must be treated as absent before following it or inspecting its destination. Add creation and removal regressions for an untracked intermediate link pointing into `docs/STATUS.md` or another gate exclusion.

### F7 — Replacing a reviewed result can preserve the earlier review

`tools/imce_os/ops.py:307–344`, `tests/os/test_repair.py:543–572`, `research/claims/CLM-OS-REFUSALS.yaml:29–31`

The amended claim says that replacing the results an earlier review saw requires a new review. The reconstruction does not enforce that distinction.

`_legacy_subject()` obtains material paths from today's citations after timestamp filtering. Its `results` dictionary independently includes every historical non-review record supporting the claims, including records that are no longer cited.

**Failing scenario**

Start with a legacy claim whose declared inputs already include every path its passing result tested. Replace that result in the claim's citations with an equivalent later passing rerun. Retain the original evidence record.

The timestamp filter removes the replacement from the reconstructed material. The declared inputs still supply every original material path, and the original evidence remains in `results`. Consequently, the historical subject still matches.

I reproduced this in memory against the repository's `CTX-CONTRACTS` records. `EVD-CONTRACTS-REVIEW-9` remained an accepted legacy subject after replacing `EVD-CONTRACTS-TEST-9` in the claims with a later equivalent result. The accepted subject differed from the current v2 subject, confirming that the legacy compatibility path supplied the acceptance.

The new replacement test deliberately drops `docs/OS.md` from the reconstructed material. It establishes rejection when replacement removes a material path. It does not establish rejection of replacement itself.

**Fix**

Recover the historical citations associated with the review and require their continued presence when applying the stated replacement rule. Alternatively, qualify the claim to describe the actual reconstruction behavior and explicitly test both replacement outcomes. Add a regression where the original and replacement results test precisely the declared inputs.

## Non-blocking observations

- **F14.** The stale-prerequisite regression now genuinely isolates `inputs_current()`. The obsolete-specification case at `tests/os/test_repair.py:835–846` establishes rejection and explicitly checks the specification-related staleness reasons. It cannot independently establish the redundant specification comparison inside `integration_problems()`, because `claim_staleness()` already rejects the claim at `tools/imce_os/ops.py:186–188`. Removing only that later comparison would leave this test passing. The recorded refusal behavior is nevertheless covered.
- **F13.** The eight-page regression exercises reconstruction beyond the former search limit. The implementation comment at `tools/imce_os/ops.py:304–306` promises that historical and current page versions are never mixed. The loop at lines 345–359 retains current values for individual pages whose historical versions cannot be substituted. The comment should describe that fallback accurately.
- The status-page workflow now stages first and scans without printing matching lines. The earlier observation about preserving a genuinely eligible M0 pass in the release-failure isolation test remains outstanding.

## Acceptance and records

| Item | Assessment |
|---|---|
| A1 | Independently checked all 33 baseline modules against 145 contexts. Every baseline module has an assignment. The new validation record reports success. |
| A2 | The recorded suite passed. F6 and F7 prevent accepting the expanded refusal and compatibility claim as written. |
| A3 | The workflow retains the required triggers, validation, OS tests, overlap checks and stale-claim report. Status regeneration remains restricted to pushes to main. |

The generated brief matches the requested review subject at `8ad3cbb1abf5`. The incremental range contains one commit, `8ad3cbb`, with the repair and the preceding round's evidence.

I verified the source hashes of the committed `EVD-OS-REVIEW-67`, `EVD-OS-TESTS-69` and `EVD-OS-VALIDATE-65` records. All three identify `39a708edb2ff`.

I also inspected the newly available, uncommitted `EVD-OS-TESTS-70` and `EVD-OS-VALIDATE-66` records. Both identify the reviewed HEAD. Their source hashes, tested-input hashes and claim specifications match. The test log reports **273 passing tests in 38.043 seconds**. The validation log reports success.

The incremental changes remain within CTX-OS outputs, its research records and the shared workflow. I found no engine, layer or numerical-invariant change.

I did not build the project, run ctest or rerun the OS suite. I used read-only inspection and in-memory checks for the two remaining counterexamples.

VERDICT: return
