---
name: unit-implement
description: Implement one IMCE work unit (PLAN.md section 9.1, step 2). Use only when the lead asks for a unit by ID.
argument-hint: [unit-id]
disable-model-invocation: true
---

Implement IMCE work unit $ARGUMENTS.

1. Run `tools/task.sh start $ARGUMENTS`. It checks that the unit may start,
   creates or switches to the unit branch, and prints your instructions.
2. If it refuses, report its message and stop. Do not work around it.
3. Otherwise follow the printed instructions exactly, from their first
   step to the report.
