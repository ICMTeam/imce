SUBJECT: 2a48027bac350beda636bdb6008aeea93c2bc8dca7fb682933517e244a8e5517

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**One blocking finding remains.** The 17 cases now exercise all 15 append sites in `semantic_problems`, including candidate-ID uniqueness and both forms of the reworded label messages. The test still claims to exercise every diagnostic, but it asserts the missing-QoI diagnostic only for `target_met`. [test_contracts.py:386](<repo>/contracts/tests/test_contracts.py:386) · [Case table:432](<repo>/contracts/tests/test_contracts.py:432)

I added one requested endpoint QoI with no result or assessment to each of `target_missed.json` and `assessment_unavailable.json`. Both records passed schema validation. The checker reported `target_missed does not cover every requested QoI` and `assessment_unavailable does not cover every requested QoI`, respectively. I then restricted that check to `target_met` in memory. Both counterexamples went undetected, while both semantic tests and the 15-site assertion still passed. [QoI coverage check:187](<repo>/contracts/tests/test_contracts.py:187)

**Fix.** Apply the existing `extra_qoi` mutation to both missing outcomes and assert each exact diagnostic. Scope the test comment to messages reachable on **schema-valid** records. The schema itself rejects `target_met` and `target_missed` without a completed attempt, and the existing schema test checks both refusals. [Schema rule:76](<repo>/contracts/schemas/0.1.0/run_record.schema.json:76) · [Schema test:483](<repo>/contracts/tests/test_contracts.py:483)

**Claims and evidence.** All three formal claims remain supported as stated, and each cites only `EVD-CONTRACTS-TEST-7`. The record is sound for the 91 passing tests at `1aff742`. I verified the test identities and statuses, log hash, four tested-input hashes, three claim-specification hashes, prerequisite manifest, and pre-recording subject. On Python 3.14.4, 88 tests passed unchanged. The sandbox prevented temporary-file creation for three `StrictJson` tests, whose assertions all passed through `validator.loads`. `tools/imce-os validate` passed. [Evidence record](<repo>/research/evidence/EVD-CONTRACTS-TEST-7.yaml:6)

**Non-blocking.** The incremental diff stays within the node’s output and records. I found no weakened prior assertion, layer violation, or engine-invariant regression. The checkout remained clean.

VERDICT: return
