# 0010. Bind unit execution and evidence to reviewed revisions

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-04 |
| Unit | S0.1 |
| Supersedes | ADR 0008 only for record publication after verified rollout |

## Context and problem

At `4205386`, check_scope.py loads paths from the working file. Policy CI
checks its self-test and PR title. task.sh has a force switch, masks
scope errors in review and prints a missing verdict without failing.
Record requires local main and uses its unit status and prompt to find a
merge. Claude permits pushing main. Its deny list and the checking
scripts run with the caller's credentials.

On 4 December 2026 the GitHub branch API reported main unprotected with
no required checks. The effective branch rules endpoint returned HTTP 403
for the private repository plan. The active account has admin access.
A successful CI run alone cannot constrain a client with that access.

## Options

| Option | Benefit | Cost |
|---|---|---|
| Working-tree allowlist and prompt | Low setup cost | An implementation can redefine what the checker validates |
| Reviewed base spec plus isolated worktrees and head-bound evidence | Auditable scope, review and retry | Requires a separate path for introducing specifications |
| Lead manually checks every Git step | Available with current hosting | Repeated work, no deterministic scope result |

## Decision and rationale

Separate specification approval from permission to implement. A new task
or revision is proposed through a lead-designated planning PR. The lead
reviews its exact diff, rationale, paths, dependencies and independent
test oracles, then merges the specification before implementation. This
path can introduce units absent from main. A PR label, branch name or its
own task file grants no authority. A gate may propose next-phase files
within its approved remit. The lead reviews those as new specifications.
S0.1 is the one-time explicitly commissioned planning change.

For a unit PR, resolve the unit, checker and approval policy from the
trusted base commit. Revalidate on base or head change. Keep scope,
dependencies, mathematics and tests immutable during implementation.
Permit only lifecycle transitions for the named unit and the exact
generated index delta. Keep reports outside tracked sources. Record the
merged PR, verified head, merge commit and test evidence in a separate
record PR from a clean worktree. Only the lead merges. Never force past
checks. See S4.3 and S4.4 for negative tests and recovery boundaries.

## Consequences and risks

The lead approved the primary roles and seven steps in PLAN section 9.
Codex may refine in scope after its independent review. CI verifies the
revised head and Claude reviews substantive Codex changes. Lead-only
merge and the two-round autonomous repair limit of ADR 0008 still apply.

S4.3 and S4.4 must pass their acceptance tests before relying on the
new controls or switching automation from direct Record pushes to
record PRs. During the transition the lead checks the SHA and review
evidence manually. Where enforceable,
require up-to-date base, trusted policy check and lead merge control.
Otherwise the lead performs an independent base-side check, retains
merge credentials and publishes/records manually if distinct restricted
credentials are unavailable. CODEOWNERS alone provides no enforcement.
Untrusted PR code never runs on the lead's GPU host.

## Verification

S4.3 exercises actual PR diffs and an authorised specification revision.
S4.4 injects failures at publication, review and record boundaries and
resumes against the exact head. Re-audit server rules and credential
permissions with the lead before enabling the revised autonomous path.
