# 0001. Founding decisions

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-04 |
| Unit | S2.1 |
| Supersedes | none |

## Context

The ICM Plan (draft v0.6, 4 December 2026) fixes nine decisions in its
section 2 and the layer rules in its section 5.2. This record enters them in
the decision log so that later records have something to supersede. It adds
nothing to the plan.

## Decision

The decisions of [PLAN.md](../PLAN.md) section 2, as made by the lead on
4 December 2026:

1. **Licence.** Apache-2.0 for everything in `imce`. All MdeCpp authors have
   agreed to Apache-2.0.
2. **Language.** C++ first (C++20). Python only for model training and as a
   binding. `asc-xde` and `asc-no` do not feed IMCE.
3. **Capacity.** One developer, full-time for the year, assisted by Codex and
   Claude.
4. **Home.** All new work lives in the GitHub organisation `ICMTeam`. `imce`
   is the engine's repository and, for now, the only one.
5. **References.** The `asc-*` and `Mde*` repositories stay where they are.
   They are references, not dependencies. Code is carried over by copying with
   attribution.
6. **Hardware.** Both CPU and GPU are supported. The GPU path is CUDA. GPU
   tests run on the lead's computer (NVIDIA GeForce RTX 3060).
7. **Visibility.** Every repository is private during development and becomes
   public once it is published.
8. **Focus.** Kinetic simulation. Fluid dynamics is treated through the BGK
   equation.
9. **Later.** Reducing BGK to Euler or Navier–Stokes in the regions where that
   is valid is future work, outside v1.0.

The layer rules of PLAN.md section 5.2 are binding in the same way.

## Consequences

- Any change to these decisions or to the layer rules needs a new record that
  supersedes this one.
- To revisit at gate M1 (7 March 2027): whether build policy, developer tools
  or the C++ foundation become their own `ICMTeam` repositories.
- To revisit before publishing (package H2): licence notices for carried-over
  code, secrets in the history, and the trust boundary of the GPU test runner.
- Open point for unit S1.1: decision 2 names Python for training and bindings.
  Whether repository tooling (checks, schema validation, data export) may also
  be written in Python is not stated and is decided in ADR 0002.
