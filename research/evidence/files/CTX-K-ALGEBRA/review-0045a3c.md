SUBJECT: 2c72f056749e964fccdea8c3182fc9845092cca2ff02195e8c4c68056090c613

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `newton.h:123,318–323,389` — A default-constructed workspace accepts an empty system with `max_iterations = 0`, then writes `norms(0)` through an empty view. A moved-from workspace has the same problem. Validate history storage before accepting the solve, document the refusal and test both cases.

2. `newton.h:380–403,422–426` — Nonfinite iterates can be returned as converged. For example, with `F(x) = 1e308/x`, `J(x) = -F(x)/x` and `x₀ = 1e308`, the finite step overflows the iterate to infinity, where the residual evaluates to zero. Check the initial and updated iterates for finiteness. Return `kNumerical`, preserve `x` and charge the work performed. Add regression tests.

3. `newton.h:324–338,483` — A one-element `x` viewing `report.residual_norm` passes validation. Resetting the report destroys the initial guess before it is copied and violates A1 on failure. Reject overlap with the report before modifying it and test this case.

4. `newton.h:69–72,411` — `NewtonJacobian` checks invocation with a const matrix lvalue, but the implementation passes a temporary. A conforming callback with a deleted rvalue overload fails to compile. Bind the Jacobian view to a const local and pass that lvalue.

5. `newton_test.cc:194,206–226,383–384` — A2 derives expected counts from the solver's own report or other counters. Consistent overcounting can pass. Use independently observed callback counts and the known five iterations for the default square-root case. Check all seven counters after the second solve.

6. `newton_test.cc:290,414–440,449` — A1 claims unchanged callback status and unchanged outputs on refusal. The tests compare only the status code, omit two report fields and skip the device-labelled vector's backing memory. Compare the diagnostics, every report field and the original host allocation.

**Non-blocking**

- `dense_test.cc:85–106` — Add a strictly larger negative pivot to distinguish magnitude selection from signed comparison. Exercise the documented rounded-singular case or qualify the claim.
- `newton.h:123–149`, `dense.h:42` — Complete public Doxygen groups and borrowed-view lifetime documentation. Name and justify numerical test tolerances under CODING_STANDARD §3.11.
- `work.h:26–27` — Signed counter overflow remains unchecked. Document the required remaining capacity or use checked accumulation.

The committed scope and layer dependencies are correct. Dense elimination, back substitution, ordinary Newton failure accounting and closed-form convergence references are sound on inspection. No existing test was weakened. Host-only execution agrees with ADR 0012. This was a read-only review of both proposed claims. No build or test was run.

VERDICT: return
