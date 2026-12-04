---
id: X0.0
package: X0
title: Short title, used for the branch name
layer: repository
size_days: 1
week: W1
depends_on: []
needs_decisions: []
implementer: claude
network: false
paths:
  - path/the/unit/may/change
  - docs/tasks/X0.0.md
  - docs/tasks/README.md
status: Not started
---

# X0.0 Short title, used for the branch name

## Goal

One paragraph: what exists when the unit is done, and which sentence of
PLAN.md it serves.

## Context

The files to read before starting, each with why. Nothing the implementer
needs may live only in a conversation.

## Specification

The mathematics, the interface and the behaviour, numbered. State names,
signatures, file locations and error behaviour. Where a choice belongs to
the lead, make it here.

## Acceptance tests

Written before the implementation. Expected values come from this file, an
exact solution or exported reference data, never from the code under test.

| Test | Check | Passes when |
|---|---|---|
| T1 | A command | An observable result |

## Out of scope

What a reasonable implementer might add and must not.

## Evidence to report

The outputs the report must contain.

## Lead inputs

Only if the unit needs something from the lead before it starts or after it
ends. Delete the section otherwise.
