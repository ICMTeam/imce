SUBJECT: f5cdc987fea3a70ea5c6fce53750df59f2af87566e13bff53c01bedc78637199

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

I reviewed `a4249bd..5a7ce65`. **Findings 1 and 4 are fixed. Finding 2 remains open. Finding 3’s semantic check is fixed, but its regression test does not exercise that check.** EVD-CONTRACTS-TEST-5 is sound as a record of 91 passing tests.

### Blocking findings

1. **The patch helper skips validation of the `from` pointer.** A `move` with `"from":"relative"` and a `copy` with `"from":"/a/~2"` both raise `PatchSubsetError`. The helper checks that `from` is a string but parses only `path`. It also classifies a move from `/a` to `/a/b` as a subset restriction, although RFC 6902 forbids moving a location into its child. Parse both pointers during the first pass, check the proper-prefix rule for `move`, and assert `PatchError` for these cases. Keep the existing valid move as the `PatchSubsetError` control. [test_contracts.py:135](<repo>/contracts/tests/test_contracts.py:135) · [RFC 6902 §§4.4–4.5](https://www.rfc-editor.org/rfc/rfc6902.html#section-4.4)

2. **The new operation lookup introduces an uncaught `TypeError`.** Both `[{"op":[],"path":"/z"}]` and `[{"op":{},"path":"/z"}]` reach dictionary membership with an unhashable key. Check that `op` is a string before looking it up, and add cases that require `PatchError`. [test_contracts.py:131](<repo>/contracts/tests/test_contracts.py:131)

3. **An out-of-bounds array index can escape as `ValueError`.** On Python 3.14.4, applying `remove` to `[0]` with a path of `/` followed by 4,301 nines reaches Python’s integer-string conversion limit before the helper checks the bounds. This is a supported operation, and the helper explicitly promises `PatchError` for an out-of-bounds index. Compare the digit string with the array bound before converting it, or translate the conversion failure into `PatchError`. Add a case above the recorded interpreter’s limit. [test_contracts.py:105](<repo>/contracts/tests/test_contracts.py:105)

4. **The failed-attempt regression test never invokes semantic validation.** It changes the attempt to `failed`, confirms schema acceptance, and inspects the status it just set. I supplied that same record to the fixture check in memory and observed the intended failure. When I removed the completed-attempt assertion in memory, both tests passed on the bad record. Extract the per-record semantic check, call it from the fixture loop, and have the regression test assert that it rejects the mutated record for lacking a completed attempt. [test_contracts.py:340](<repo>/contracts/tests/test_contracts.py:340) · [test_contracts.py:371](<repo>/contracts/tests/test_contracts.py:371)

### Closed findings and evidence

- Both public validation entry points now check registered references before validation or dispatch. The new test exercises an unrelated broken reference with an unknown version, an unknown contract, and a non-object document. [validator.py:537](<repo>/contracts/validator.py:537) · [test_validator.py:369](<repo>/contracts/tests/test_validator.py:369)
- The revised ADR claim matches the three ordered pre-1.0 bump rules. Changing any one clause or the precedence sentence in memory made the policy test fail. The ADR also now states the whole-document patch restriction. [ADR 0005:179](<repo>/docs/decisions/0005-contracts.md:179) · [test_contracts.py:541](<repo>/contracts/tests/test_contracts.py:541)
- A1 passed for all 14 valid and 50 malformed fixtures. A2’s vocabulary checks passed. The committed changes stay within the node’s outputs and research records. I found no layer or engine-invariant violation.
- I verified the evidence log’s SHA-256, all 91 test identities and statuses, four tested-input hashes, three claim-specification hashes, the CTX-OS manifest binding, and the pre-recording subject. The tested paths are identical at `26e1e61` and `HEAD`. On Python 3.14.4, 88 tests passed unchanged and the three temporary-file cases passed through `validator.loads`. `tools/imce-os validate` passed, and the checkout remained clean. [EVD-CONTRACTS-TEST-5.yaml:6](<repo>/research/evidence/EVD-CONTRACTS-TEST-5.yaml:6)

VERDICT: return
