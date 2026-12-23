SUBJECT: 1fdcdbe6bcf193eac7db82364805f5b30c7b8caabe2e5139d5645cf5a12a5130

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
| F34. Regeneration can turn conflicting duplicate ledger entries into usable evidence | Fixed for two individually well-formed entries. See F35. |
| F35. Regeneration retains a repeated key when one occurrence is malformed | New, blocking |
| F36. Regeneration retains a disproved entry and reports its objects missing | New, blocking |

## Blocking findings

### F35. Regeneration counts duplicate keys only after removing malformed entries

`tools/imce_os/history.py:274–281`, `tools/imce_os/history.py:312–318`, `tests/os/test_history.py:270–290`, `research/claims/CLM-OS-REFUSALS.yaml:56–59`

The revised claim says regeneration excludes entries whose key is listed twice, in either order. The new implementation counts occurrences after filtering entries through `_entry_problems()`.

Ordinary validation counts keys from every dictionary entry. Regeneration counts only individually valid entries. Those two definitions of a repeated key disagree.

**Failing scenario**

Use the existing `LedgerRegeneration` fixture and its single-branch clone without the reviewed commit's objects.

1. Supply `self.entry(PAGE)` as the first entry.
2. Supply `self.entry(PREFACE)` with its `commit_object` replaced by the escaped unpaired surrogate from F33. Keep the same commit ID and path.
3. Ordinary validation rejects the ledger. Neither entry is usable.
4. Run `history record` in the clone.
5. The malformed occurrence is discarded at lines 275–276. The remaining occurrence receives a count of one at lines 278–281.
6. Recalculation cannot recover the file, so the valid occurrence survives through `kept`. The regenerated ledger contains the repeated key, and the historical review can count again.

Reversing the entries produces the same result.

The new duplicate regression supplies two individually valid entries. The surrogate regression supplies one malformed entry. Neither covers their combination.

**Fix.** Count identifiable `(commit, path)` pairs from the original entries before filtering individual entries. Retain a candidate only when its key occurred exactly once and its own validation succeeds. Recompute repeated keys from the objects where available.

Add both mixed-entry orders to the clone regression. Assert an empty usable ledger, historical review rejection and unsound node health after regeneration. Retain the successful reconstruction and valid unique-entry cases.

### F36. Regeneration preserves an entry even when the available Git tree disproves it

`tools/imce_os/history.py:130–142,194–200,332–349`, `tools/imce_os/cli.py:242–272`, `research/claims/CLM-OS-REFUSALS.yaml:50–59`

The new `kept` diagnostic says the entry's objects are absent from the clone. The implementation has established only that `_object_file()` returned `None`.

That result also occurs when the commit and tree are available and establish that the named path is absent, a directory or a symbolic link. In those cases the repository can establish that the ledger's purported regular-file digest is wrong.

The clash check compares only keys present in `new`. A disproved entry never enters `new`, so it survives through `kept`.

**Failing scenario**

1. Extend the squash-merged fixture with a deleted branch commit `C` whose tree lacks `docs/OS.md`, while retaining all of `C`'s objects in the original repository.
2. Name `C` in the legacy review record, as the tag fixture changes the review commit at `tests/os/test_history.py:325–326`.
3. Supply a unique ledger entry containing `C`'s genuine raw commit object, the path `docs/OS.md` and the digest of `PAGE`.
4. `history check` finds the discrepancy because the commit exists but has no regular file at that path.
5. `history record` accepts the entry into `kept`. The attempted historical read adds its key to `UNRECOVERABLE`, and no corresponding key enters `new`.
6. The command succeeds, writes the disproved entry back and reports that its objects are absent.
7. Subsequent ordinary reads can use the retained digest to reconstruct the legacy subject through `tools/imce_os/ops.py:365–371`. The fixture already contains a reachable version of `PAGE` with the required exports.

The resulting record can authorize a review using a file that Git establishes was absent at the named commit. Running `history check` immediately after successful regeneration still reports the error.

The retention behavior predates this round. The revised claim and new diagnostic now explicitly characterize the retained entry as valid and its objects as missing.

**Fix.** Distinguish an unavailable commit or necessary object from an available tree that disproves the entry. Preserve a valid unique entry when the necessary objects are unavailable. When the available tree proves the named regular file does not exist, omit the entry or refuse regeneration with an explicit discrepancy diagnostic.

Add a regression covering the original repository with the disproving objects present. Check the historical review decision and the regenerated ledger, alongside the existing positive case for a clone genuinely lacking the objects.

## Confirmed repairs

**F32.** `tests/os/test_queue.py:166–194` makes eight lookups across both homes and four independently checked request IDs. Each result must have the expected ID, command list and verdict. The sequential-ID, execution-order and runner-exclusion assertions remain intact.

**F33.** `tools/imce_os/history.py:230–251` catches `UnicodeEncodeError` and classifies an unencodable object as invalid. Both ordinary reads and regeneration use that classification. The added format-table case and dedicated regeneration test cover validation, an empty usable ledger, controlled `history check` failure and successful reconstruction from available objects.

**F34.** Two individually well-formed conflicting entries are now excluded in either order. The clone regression checks the diagnostic, resulting ledger, review rejection and affected node's health. The original repository reconstructs the expected page digest. A separate regression establishes retention of a valid unique entry in the clone.

## Evidence integrity

I independently recomputed the evidence source hashes, tested-input hashes with applicable ownership exclusions, and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-REVIEW-93 | 21 | Match against `5653e040be87` |
| EVD-OS-VALIDATE-94 | 21 | Match against `adc45b87a357` |
| EVD-OS-TESTS-95 | 26 | Match against `adc45b87a357` |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

EVD-OS-VALIDATE-94 and EVD-OS-TESTS-95 appeared in the working tree during this review. Both name the requested commit and subject. I treated them as supplementary evidence outside the committed diff.

The completed suite record reports **331 passing tests in 157.448 seconds**. The previous 323 test identities remain. The eight additions comprise three new regression methods and five inherited executions. I found no weakened assertion, removed refusal behavior or unexpected skip.

I independently compared the committed ledger's raw commit object and page digest against Git at `56171562274e76519930be6c0fb5b8a4a3ad3879`. Both match. F35 and F36 concern regeneration behavior in additional states. The committed ledger entry itself is correct.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass on recorded evidence. Validation reports success. All 33 baseline modules independently match at least one context assignment. |
| A2 | The recorded suite passes, including all five required refusal categories. The expanded ledger claim remains unsupported in the respects identified in F35 and F36. |
| A3 | Pass. The unchanged CI workflow retains the required triggers and checks. The retained CI evidence matches its workflow and specification. |

## Scope and non-blocking observations

I reviewed `5653e040be87..adc45b87a357` and both commit messages. All eight changed paths are CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no layer or engine-invariant violation and no regression in F1–F31 attributable to this round.

**F19 remains open.** `research/runs/CTX-OS.jsonl:49` records 88 contexts. I independently counted 89 matching context manifests at `e9805c195a8d`. An appended clarification would reconcile the record.

**Independent expectations.** The new fixture at `tests/os/test_history.py:265–268` obtains commit text and page digests through production helpers. The expected digests at lines 289 and 310 also use `model.sha256_bytes`. Direct Git object reads and `hashlib.sha256` would make these expectations more independent.

**Reconstruction coverage.** At `tests/os/test_history.py:286`, the correct digest is already the last duplicate. Supplying two distinct incorrect digests would more directly demonstrate reconstruction from Git in the original repository.

**Test accounting.** Inheriting `SquashMergedReview` adds five repeated executions. The recorded test count is accurate. The suite also retains two temporary-directory cleanup warnings, neither of which caused a failure.

I conducted this independent review read-only. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
