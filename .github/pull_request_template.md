## Summary

Unit: <!-- for example S3.2 -->

<!-- What changed, in two or three sentences. -->

## Contracts

- [ ] Public interfaces and numerical behaviour are unchanged, or the decision record is linked.
- [ ] Layer dependencies are unchanged, or changed as the unit says.
- [ ] CPU and CUDA support is stated for everything added.
- [ ] Copied code is listed in `NOTICE`, with its source and commit.

## Verification

| Test | Command | Result |
|---|---|---|
| T1 | | |

Tool versions:

Not done, and why:

## Verifier's checks (AGENT_GUIDE.md section 7)

- [ ] Every acceptance test exists, tests what the unit says, and passes when rerun.
- [ ] Expected values come from the unit, an exact solution or reference data.
- [ ] No test was weakened, skipped or deleted.
- [ ] Only paths in the unit's `paths` changed (`python3 tools/check_scope.py <ID>`).
- [ ] The binding rules and the two standards hold.
- [ ] Nothing outside the unit's scope was added.
