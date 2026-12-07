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
signatures, file locations and error behaviour. Make the technical
choices here, with their evidence (ADR 0015).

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

Only if the unit needs something only the lead can give (ADR 0015, Part A
item 1): an authorisation, an account, a device run, spending or an
external agreement. Delete the section otherwise.
