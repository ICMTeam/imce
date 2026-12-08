---
name: unit-record
description: Write the evidence record of a merged IMCE work unit (PLAN.md section 9.1, step 7). Use only for a unit whose pull request the lead has merged.
argument-hint: [unit-id]
disable-model-invocation: true
---

Record IMCE work unit $ARGUMENTS. On the GPU host stop if the commands
below would select candidate tools. Use the approved external dispatcher
or the manual path in AGENT_GUIDE §5.

1. Run `git branch --show-current`. If the branch is not `<id>-record`
   (the unit ID in lower case), say so and stop: after the lead has merged
   the unit, `tools/task.sh record <ID>` creates that branch from the
   fetched `origin/main`. A record is its own pull request (ADR 0010).
2. Run `tools/task.sh prompt record $ARGUMENTS` and follow the printed
   instructions exactly.
