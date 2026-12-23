SUBJECT: 896a6c437a403791de48ee17cd7eef4e429ec4164cbc3bfac449fb917093a630

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Fixed under the narrowed claim |
| F7. Legacy reviews after reruns | Fixed under the narrowed claim |
| F8. Integration evidence freshness | Fixed |
| F9. Independent compatibility expectations | Fixed |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | Fixed |
| F12. Export views conceal missing inputs | Fixed |
| F13. Legacy subject reconstruction truncates valid candidates | Fixed |
| F14. Integration freshness tests conflate rejection reasons | Fixed for the claimed refusal behavior |
| F15. New review-subject behavior lacks the claimed regression coverage | Fixed |
| F16. Excluded files affect the digest through tracked links | Fixed |
| F17. Legacy reviews can authorize unreviewed failure retirements | Fixed |
| F18. An invalid named successor is accepted when an ordinary rerun exists | Fixed |
| F19. Incorrect count of affected contexts | Open, non-blocking |
| F20. Autodev cannot stop its runner on normal lane completion | Fixed |
| F21. Clone-equivalence tests bypass the affected node's health calculation | Fixed |
| F22. The runner lock is scoped to a queue directory | Fixed under the documented production configuration |
| F23. Interrupted commands can overlap their retries | Fixed under the narrowed claim |
| F24. Distinct queued executions can resolve the same recorded failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger validation accepts malformed content | Fixed for the previously reported cases |
| F27. A retry can record output from the interrupted attempt | Fixed |
| F28. An unreachable annotated tag object can authorize release history | Fixed |
| F29. Ledger validation accepts invalid repository paths | Fixed |
| F30. The machine-wide runner cannot service submissions from another home | Fixed |
| F31. A tag-object ledger entry can still authorize a historical review | Fixed |
| F32. The cross-home test does not establish that each home finds every result | Fixed |
| F33. An unencodable commit object crashes ledger validation and regeneration | Fixed |
| F34. Regeneration can turn conflicting duplicate ledger entries into usable evidence | Fixed |
| F35. Regeneration retains a repeated key when one occurrence is malformed | Fixed |
| F36. Regeneration retains a disproved entry and reports its objects missing | Fixed |

**No new blocking findings.**

## Confirmed repairs

### F35. Repeated keys involving malformed entries

`tools/imce_os/history.py:281–291,322–328`  
`tests/os/test_history.py:292–303`

Regeneration now counts keys across every dictionary entry before applying individual entry validation. It retains a candidate only when its key occurs once and its own validation succeeds.

The new regression exercises both orders of the valid entry and the entry containing an unpaired surrogate. It uses a single-branch clone lacking the reviewed commit's objects and independently requires:

- Successful regeneration.
- A well-formed, empty ledger.
- Rejection of the historical review.
- Unsound health for `CTX-TIME`.

The original conflicting-duplicate regression and positive reconstruction and retention cases remain intact. The implementation and tests resolve the previously reported failure.

### F36. Entries disproved by available objects

`tools/imce_os/cli.py:262–272`  
`tools/imce_os/history.py:186–190,342–364`  
`tests/os/test_history.py:305–326`

The disagreement check now covers retained entries absent from the newly calculated results. Where the commit exists locally, regeneration independently reads the regular file from Git and compares its digest with the retained digest.

A missing path, directory, symbolic link or different file digest produces a disagreement. The command raises `StateError` before writing the ledger.

The new regression constructs a deleted branch commit whose tree lacks `docs/OS.md`, substitutes that commit into the historical review and supplies an entry claiming the original page digest. It requires `history check` to exit 1, `history record` to exit 2 with the offending commit identified, and the ledger to remain byte-for-byte unchanged.

The existing positive case at `tests/os/test_history.py:328–334` continues to establish retention when the clone genuinely lacks the commit.

The distinction between ordinary ledger reads and object-backed verification remains consistent with the lead's clone-equivalence requirement. The regression establishes the claimed recording refusal.

## Evidence integrity

I independently reconstructed both review subjects from their respective committed contexts, claim specifications, material and outputs. The previous subject matches EVD-OS-REVIEW-96, and the current subject matches the requested digest.

I also independently recomputed the evidence source hashes, tested-input hashes with applicable ownership exclusions, and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-REVIEW-96 | 21 | Match against `569d3f1530e0` |
| EVD-OS-VALIDATE-97 | 21 | Match against `71daa36cce46` |
| EVD-OS-TESTS-98 | 26 | Match against `71daa36cce46` |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

EVD-OS-VALIDATE-97 and EVD-OS-TESTS-98 appeared in the working tree during this review. Both name the requested commit and subject. I treated them as supplementary evidence outside the committed diff.

The completed suite record reports **333 passing tests in 124.613 seconds**. All 331 previous test identities remain. The two additions are precisely the F35 and F36 regression methods. I found no weakened assertion, removed refusal behavior or unexpected skip.

The committed ledger's raw commit object and page digest independently match Git at `56171562274e76519930be6c0fb5b8a4a3ad3879`.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass. Recorded validation succeeded. All 33 baseline modules independently match at least one context assignment. |
| A2 | Pass. The recorded suite succeeded, including the five required refusal categories and both new ledger regressions. |
| A3 | Pass. The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. The retained CI evidence matches its workflow and specification. |

## Scope and invariants

I reviewed `569d3f1530e0..71daa36cce46` and both intervening commit messages.

All seven changed paths belong to CTX-OS outputs or its own research records. The binding-rule export and coding standard remain unchanged. The diff introduces no dependency, engine-layer change or engine-invariant violation.

The previous failed review remains recorded with its original subject and source digest. The current claims still require the normal evidence attachment, sealing and gluing steps.

## Non-blocking observations

**F19 remains open.** `research/runs/CTX-OS.jsonl:49` records 88 contexts. I independently counted 89 matching context manifests at `e9805c195a8d`. An appended clarification would reconcile the record.

**Independent expectations.** The fixture at `tests/os/test_history.py:265–268` still obtains commit text and page digests through production helpers. Direct Git object reads and `hashlib.sha256` would improve independence. The new regressions' decisive expectations are independently specified exit codes, ledger contents, review decisions, health outcomes and unchanged bytes.

**Duplicate reconstruction coverage.** At `tests/os/test_history.py:286`, the correct digest is already the last duplicate. Two distinct incorrect digests would more directly demonstrate reconstruction from Git.

**Unavailable subordinate objects.** `tools/imce_os/cli.py:265–267` conservatively refuses regeneration when the commit exists but a necessary tree or blob cannot be read. The revised claim explicitly limits retention to a missing commit. This distinction does not undermine the recorded cases.

**Test accounting.** The completed suite retains two temporary-directory cleanup warnings. Neither caused a failure.

I conducted this independent review read-only. I did not build the project, run CTest or execute the OS test suite.

VERDICT: accept
