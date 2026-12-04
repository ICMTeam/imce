---
name: unit-record
description: Write the evidence record of a merged IMCE work unit (PLAN.md section 9.1, step 5). Use only when the lead asks for it by ID.
argument-hint: [unit-id]
disable-model-invocation: true
---

Record IMCE work unit $ARGUMENTS.

1. Run `git branch --show-current`. If the branch is not `main`, say so and
   stop: a unit is recorded on `main`, after the lead has merged it.
2. Run `tools/task.sh prompt record $ARGUMENTS` and follow the printed
   instructions exactly.
