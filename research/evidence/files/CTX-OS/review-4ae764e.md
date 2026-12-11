SUBJECT: 1404ca19b1cc6fefeabf11fe7122923ea30e851df29bf52334491ac5a49b60b9

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

All three claims still hold as stated. Validation exited 0, `EVD-OS-TESTS-61` records 215 passing tests, and `EVD-OS-CI-7` still matches the workflow. I verified the source hashes, tested inputs and claim specifications for all three records. The defect is in the new regression test.

**Blocking — the test reverses the legacy coverage case.** It declares `core` and changes the evidence to name only `core/api.json`. Even an implementation that still credited a tested parent directory would emit the expected diagnostic here. The test would therefore pass while an old seal declaring `core/api.json` and testing only `core` remained fresh. [tests/os/test_imce_os.py:2372](<repo>/tests/os/test_imce_os.py:2372)

Fix the fixture to declare the child, cite a passing record for the parent, and give the legacy seal matching hashes and fingerprint. Assert that the missing child name is the **only** staleness reason. I checked that case in memory and the current implementation reported exactly that reason.

VERDICT: return
