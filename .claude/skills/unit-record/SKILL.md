---
name: unit-record
description: Write the evidence record of a merged IMCE work unit (PLAN.md section 9.1, step 7). Use only when the lead asks for it by ID.
argument-hint: [unit-id]
disable-model-invocation: true
---

Record IMCE work unit $ARGUMENTS.

1. Run `git branch --show-current`. If the branch is not `<id>-record`
   (the unit ID in lower case), say so and stop: after the lead has merged
   the unit, `tools/task.sh record <ID>` creates that branch from the
   fetched `origin/main`. A record is its own pull request (ADR 0010).
2. Run `tools/task.sh prompt record $ARGUMENTS` and follow the printed
   instructions exactly.
