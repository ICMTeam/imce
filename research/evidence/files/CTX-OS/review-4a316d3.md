SUBJECT: d6928f5a12cafd62908636569a4ebb3ad97dc282e2addf6e654bba8388d4cb8a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Open — the previous example is fixed, but absolute routes can still observe untracked components |
| F7. Legacy reviews after reruns | Open — identical tested paths do not guarantee retention of the review |
| F8. Integration evidence freshness | Fixed |
| F9. Independent compatibility expectations | Fixed |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | Fixed |
| F12. Export views conceal missing inputs | Fixed |
| F13. Legacy subject reconstruction truncates valid candidates | Fixed — the documentation now describes the per-page fallback |
| F14. Integration freshness tests conflate rejection reasons | Fixed for the claimed refusal behavior |
| F15. New review-subject behavior lacks the claimed regression coverage | Fixed |
| F16. Excluded files affect the digest through tracked links | New — blocking regression introduced by the F6 repair |

## Blocking findings

### F6 — Absolute links can still observe untracked route components

`tools/imce_os/model.py:402–405,419–422,461–477`; `tests/os/test_repair.py:733–760`

The reordered checks fix the previous `three -> into -> docs/STATUS.md` example. The tracked-only resolver still normalizes absolute link targets before walking their components.

**Failing scenario**

1. Commit a symbolic link whose target is the absolute path `<repo>/scratch/../AGENTS.md`, with `scratch` absent.
2. Take the whole-tree digest.
3. Create an untracked regular file named `scratch`.
4. Take the digest again.

`os.path.normpath()` removes `scratch/..` before `_tracked_route()` examines it. The resolver consequently returns the tracked `AGENTS.md` in both states. The subsequent `os.stat(item)` observes the actual filesystem and changes the contribution from `untraversable:ENOENT` to `untraversable:ENOTDIR`.

The untracked file therefore changes the digest, contrary to `CLM-OS-REFUSALS` and `docs/OS.md:255–259`. This also violates the documented requirement to walk a route before eliminating `..`.

**Fix**

Preserve the components of absolute in-repository targets when entering the tracked-only walker. Check each component before processing a subsequent `..`. Add a regression covering creation and removal of an untracked regular file in this position.

### F7 — A replacement testing precisely the same paths can invalidate the review

`research/claims/CLM-OS-REFUSALS.yaml:29–32`; `tools/imce_os/ops.py:328–346`; `tests/os/test_repair.py:543–579`

The amended claim says that a replacement testing the same paths needs no new review. The new positive regression establishes this only when every tested path is also a declared claim input.

The reconstruction filters the current citations by timestamp before collecting material. A later replacement contributes none of its tested paths to that historical candidate, even when it repeats every path of the original result.

**Failing scenario**

1. Review a legacy claim declaring `core` as its input, with a result testing both `core` and `docs/OS.md`.
2. Record a later passing result on unchanged content testing **both** `core` and `docs/OS.md`.
3. Replace the original citation with the later result, retaining the original evidence record.

The reconstructed material loses `docs/OS.md`. The historical subject consequently fails to match despite identical tested paths.

I reproduced this in memory using the repository's `CTX-F-LINALG` records. `EVD-LINALG-REVIEW-8` initially matched an accepted subject. Replacing the citation of `EVD-LINALG-REFERENCES-1` with a later copy carrying the same tested inputs, including `docs/dependencies.json`, removed that match.

The new positive test sets `extra=False`, eliminating the condition that exposes the discrepancy.

**Fix**

Either recover the historical material when an equivalent replacement preserves it, or qualify the claim to say that replacement retains the review when all originally reviewed material remains reconstructible from declared inputs and surviving historical citations. Add a regression where both results test the same additional path.

### F16 — Tracking an excluded link target changes the whole-tree digest

`tools/imce_os/model.py:399–406`; `tools/imce_os/ops.py:1331–1349,1401–1403`

The new early return for tracked-route errors precedes the exclusion check. This makes the existence of an excluded target in Git observable through an otherwise unchanged tracked link.

**Failing scenario**

1. Commit a symbolic link `one -> research/evidence/files/gates/future.json` before the target exists.
2. Take the whole-tree digest.
3. Record and commit the excluded gate result file at that path.
4. Take the digest again.

Initially `_tracked_route()` returns `ENOENT`, producing a contribution containing `untraversable:ENOENT`. Once the excluded file is tracked, the resolver succeeds and `_route_enters()` returns true, producing only the link text.

I confirmed the two distinct contributions in memory using `docs/STATUS.md`, the actual gate exclusions and simulated Git membership. The previous ordering returned the link text in both states.

This contradicts the gate digest's exclusion of its own receipts, glue manifests, run logs and status page. In the gate-receipt example, recording a run can invalidate its own tree digest.

**Fix**

Make exclusion recognition part of tracked-only traversal. Recognize an explicitly reached excluded path before requiring its existence, while refusing to follow an untracked intermediate link. Test both direct excluded targets becoming tracked and untracked intermediate links entering exclusions.

## Non-blocking observations

- The new M0 regression establishes that the earlier pass actually latches M0 while the release remains closed.
- The per-page fallback documentation is corrected. The preceding sentence in `tools/imce_os/ops.py:302–304` still describes replacement as uniformly requiring a new review. It should follow the final F7 rule.
- The earlier F14 qualification remains unchanged. The obsolete-specification case demonstrates rejection through the existing staleness checks.

## Acceptance and records

| Item | Assessment |
|---|---|
| A1 | Independently checked all 33 baseline modules against 145 contexts. Every baseline module has an assignment. The new validation record reports success. |
| A2 | The recorded suite passed. F6, F7 and F16 prevent accepting the expanded behavior as stated. |
| A3 | The unchanged workflow retains the required triggers and checks. The recorded manual dispatch succeeded. |

The generated brief matches the requested subject at `4a316d357844`. The incremental range contains one commit, `4a316d3`.

I verified the source hashes of the committed `EVD-OS-CI-11`, `EVD-OS-REVIEW-68`, `EVD-OS-TESTS-70` and `EVD-OS-VALIDATE-66` records. All identify `8ad3cbb1abf5`. The CI workflow hash remains current.

I also inspected the newly available, uncommitted `EVD-OS-TESTS-71` and `EVD-OS-VALIDATE-67` records. Both identify the reviewed HEAD. Their source hashes, tested-input hashes and claim specifications match. The test log reports **275 passing tests in 38.945 seconds**. The validation log reports success.

The incremental changes remain within CTX-OS outputs and its research records. I found no weakened existing assertion, engine change, layer violation or numerical-invariant change.

I did not build the project, run ctest or rerun the OS suite. I used read-only inspection and in-memory checks.

VERDICT: return
