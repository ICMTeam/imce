SUBJECT: ec1c916da5a0d09403114b5f036a1e91720cf3e98a1bd72540daac95736f7681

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
| F23. Interrupted commands can overlap their retries | Fixed under the narrowed claim. Unreadable environments are explicitly excluded. |
| F24. Distinct queued executions can resolve the same recorded failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger validation accepts malformed content | Fixed for the previously reported cases. See F33. |
| F27. A retry can record output from the interrupted attempt | Fixed |
| F28. An unreachable annotated tag object can authorize release history | Fixed |
| F29. Ledger validation accepts invalid repository paths | Fixed |
| F30. The machine-wide runner cannot service submissions from another home | Fixed in the implementation. See F32 for the regression coverage. |
| F31. A tag-object ledger entry can still authorize a historical review | Fixed |
| F32. The cross-home test does not establish that each home finds every result | New, blocking |
| F33. An unencodable commit object crashes ledger validation and regeneration | New, blocking |
| F34. Regeneration can turn conflicting duplicate ledger entries into usable evidence | New, blocking |

## Blocking findings

### F32. The cross-home regression checks only results submitted from the same home

`tests/os/test_queue.py:170–189`, `research/claims/CLM-OS-REFUSALS.yaml:59–62`

The test explicitly says that each home finds every result. Its submission loop alternates homes A, B, A, B. Its retrieval loop selects exactly the same home for each request using `n % 2`.

Consequently, the four lookups are A–1, B–2, A–3 and B–4. None exercises retrieval from the other home.

**Failing scenario.** A regression permits `queue wait` to retrieve only requests submitted from the caller's home. The runner still discovers and executes all four requests through the shared queue. The present regression passes, although neither home can retrieve every result.

The test also checks only the returned verdict. All four requests pass, so a lookup returning the wrong successful request would satisfy that assertion.

**Fix.** Iterate over both homes and all four request IDs, making eight lookups. Assert the returned ID and the expected command or another independently known request-specific value alongside the verdict. Retain the existing unique-ID, execution-order and runner-exclusion checks.

The implementation itself uses the shared queue root for `wait`, `status` and `result`. This finding concerns what the regression claims to demonstrate.

### F33. A malformed commit object can crash the ledger reader

`tools/imce_os/history.py:207–216,230–247,269–272,303–305`, `tools/imce_os/cli.py:229–242`, `tests/os/test_history.py:201–251`

The new `_commit_id()` calls `text.encode("utf-8")` without handling `UnicodeEncodeError`. `_entry_problems()` checks that the value is a string but does not establish that it can be encoded.

Python's JSON decoder accepts an escaped unpaired surrogate as a Python string. The ledger file itself can therefore contain valid ASCII bytes and reach this code through the ordinary JSON reader.

**Failing scenario.** Start with the valid ledger fixture. Keep its full commit ID, normal path and digest, but replace `commit_object` with the JSON string `"\ud800"`.

1. `_ledger_data()` successfully decodes the JSON.
2. `_entry_problems()` accepts the value's Python type.
3. `_commit_id()` raises `UnicodeEncodeError`.
4. `validate`, `history check` and ordinary ledger reads fail through an exception instead of reporting an unusable entry.
5. `history record` encounters the same exception while selecting entries to retain.

This contradicts the malformed-ledger refusal and regeneration behavior in `research/claims/CLM-OS-REFUSALS.yaml:53–57`. The existing malformed-ledger test explicitly requires a controlled format error at `tests/os/test_history.py:244`.

**Fix.** Treat a commit object that cannot be encoded as UTF-8 as an entry-format problem. Handle the encoding failure within entry validation so both ordinary reads and `valid_only=True` use the same classification. Add an escaped-surrogate fixture covering validation, the empty usable ledger, controlled `history check` failure and regeneration.

### F34. Regeneration silently selects a digest from conflicting duplicate entries

`tools/imce_os/history.py:194–201,258–275,303–309`, `tools/imce_os/cli.py:242–269`, `docs/OS.md:121–128`, `tests/os/test_history.py:226,236–245`

Ordinary validation correctly rejects repeated `(commit, path)` keys. The new regeneration path bypasses that check.

`ledger_entries(valid_only=True)` evaluates entries individually and then constructs a dictionary. When two otherwise well-formed entries have the same key and different digests, the last entry wins.

The subsequent comparison against recomputed entries protects only keys present in `new`. A single-branch clone lacking the original commit object cannot recompute the conflicting key.

**Failing scenario.**

1. Use the existing squash-merged review fixture and its single-branch clone.
2. Supply two entries for the same unreachable commit and `docs/OS.md`, both carrying its genuine raw commit object. Give one the digest of `PAGE` and the other the digest of `PREFACE`.
3. Ordinary validation rejects the duplicate ledger. Neither entry is usable.
4. Run `history record` in the clone lacking that commit's Git object.
5. Both entries individually survive `_entry_problems()`. Dictionary construction picks whichever digest occurs last.
6. Recalculation cannot recover the file, so the key is absent from `new`. The clash check consequently cannot detect the disagreement.
7. Regeneration writes a structurally valid ledger containing the selected digest. With `PAGE` last, the legacy review can count again. With `PREFACE` last, it cannot.

Thus the ordering of conflicting invalid evidence determines the regenerated review decision. The command can even report that it left out the entry while retaining it through `kept`.

The new commit-object check establishes the commit identity. It does not resolve disagreement about the file digest at that commit.

**Fix.** Group candidate entries by `(commit, path)` before retaining them. Never select an arbitrary member of a conflicting group. Recompute the digest from the original objects when available. Otherwise omit the ambiguous key or refuse regeneration with an explicit diagnostic. Preserve independently valid, unambiguous entries.

Add a regression using both duplicate orders in the clone without the objects. Check regeneration, usable digests and historical review health. Also cover successful reconstruction in the repository holding the original objects.

## Confirmed repairs

**F23.** The claim, operating rules and module documentation now disclose the unreadable-environment limitation. The existing worker regression exercises a separately sessioned worker with an observable inherited marker, checks that it survived the runner, verifies its absence before the retry command succeeds and checks that its activity stopped. The previous `PR_SET_DUMPABLE` scenario falls outside the revised claim.

**F30.** `queue_root()` now supplies the default `/var/tmp/imce-queue` independently of `HOME` and repository. Submission locking, request allocation, runner locking, execution, status and result retrieval use that common root. The revised fixture establishes interleaved submissions with four distinct sequential IDs, execution in the expected order and refusal of a second runner under the other home.

**F31.** The raw commit object is checked against the Git commit-object ID before the ledger entry becomes usable. The new fixture supplies the deleted annotated tag's ID with the actual pointed-to commit's content and matching historical page digest. It checks rejection through validation, `digest_at()`, historical review reconstruction and node health in both repositories. It also checks regeneration in the original repository. The valid unreachable-commit fixtures remain.

## Evidence integrity

I independently recomputed the evidence source hashes, tested-input hashes with applicable ownership exclusions, and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-REVIEW-90 | 21 | Match against `9784e582fb8e` |
| EVD-OS-VALIDATE-91 | 21 | Match against `2db8dcb2f299` |
| EVD-OS-TESTS-92 | 26 | Match against `2db8dcb2f299` |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

EVD-OS-VALIDATE-91 and EVD-OS-TESTS-92 appeared in the working tree during this review. Their records name the requested commit and subject. I treated them as supplementary evidence outside the committed diff.

The completed suite record reports **323 passing tests in 126.766 seconds**. Of the 317 previous test identities, 316 remain unchanged. The former cross-home exclusion test has been expanded and renamed, retaining its exclusion assertion. The new history subclass contributes one new regression and five inherited tests. I found no deleted refusal behavior, unexpected skip or weakened existing assertion.

I independently compared the committed ledger's `commit_object` with the raw Git commit object at `56171562274e76519930be6c0fb5b8a4a3ad3879`. They match byte for byte. Its recorded page digest also matches the raw SHA-256 of `docs/OS.md` at that commit. F33 and F34 concern additional states the implementation accepts or mishandles. The committed ledger entry itself is correct.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass on recorded evidence. Validation reports success. I independently confirmed that all 33 baseline modules have context assignments. |
| A2 | The recorded suite passes, including the five required refusal categories. The expanded claim remains unsupported in the respects identified in F32–F34. |
| A3 | Pass. The unchanged workflow retains the required triggers and checks. The retained CI evidence matches its workflow and specification. |

## Scope and non-blocking observations

I reviewed the committed range `9784e582fb8e..2db8dcb2f299` and both commit messages. All eleven changed paths are CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no layer or engine-invariant violation and no regression in F1–F18 attributable to this round.

**F19 remains non-blocking.** The reservation at `research/runs/CTX-OS.jsonl:49` records 88 contexts. I independently counted 89 matching context manifests at `e9805c195a8d`. An appended clarification would reconcile the record.

**Independent expectations.** The output-hash assertion at `tests/os/test_queue.py:275` still uses the producer's hash helper. The new tag fixture at `tests/os/test_history.py:268–269` also obtains its commit text and page digest through production helpers. Direct Git object reads and `hashlib.sha256` would make these fixture inputs more independent. The ancestor comparison at `tests/os/test_history.py:323–324` could additionally assert the independently expected `False`.

**Test accounting.** Inheriting `SquashMergedReview` for the tag regression repeats five existing tests. The recorded count is accurate, though the six additional executions represent one new history scenario.

The recorded suite retains two temporary-directory cleanup warnings. Neither caused a test failure.

I conducted this independent review read-only. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
