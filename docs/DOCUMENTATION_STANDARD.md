# Documentation standard

| | |
|---|---|
| Status | Binding. Accepted with [ADR 0002](decisions/0002-toolchain-platforms-conventions.md) on 2026-12-04. |
| Derived from | asc-cpp 1.0.0 at `956a0c9` and MdeCpp at `f6294e9`, read on 4 December 2026 |
| Companion | [CODING_STANDARD.md](CODING_STANDARD.md) |

## 1. What the references do

| Topic | asc-cpp | MdeCpp |
|---|---|---|
| API comments | Doxygen `/** */` blocks on every public declaration, grouped with `@ingroup`; the build fails on any Doxygen warning | `///` preferred by `CLAUDE.md`; numerical headers such as `odeint/imex.h` carry none |
| Required content | Parameters, return and failure behaviour, pre- and postconditions, ownership and lifetime, concurrency, CPU and GPU availability, complexity where it is part of the contract (`CONTRIBUTING.md`) | "Every public class, function, and constant must have a Doxygen block" |
| Repository documents | `docs/README.md` index; `docs/modules/<module>.md`; `docs/architecture/`; decision records; machine-readable `docs/contracts/`; `docs/references.md`; `docs/provenance/`; `CHANGELOG.md`; `CONTRIBUTING.md` | `CLAUDE.md`; migration trackers `docs/migration.md`, `docs/approx_migration.md`, `docs/physics_migration.md` |
| Decision records | Status, Context, Decision, Consequences, Verification | None |
| Examples | Sources in `examples/` are the snippets the API pages show, and must compile and run | Two example programs |

IMCE adopts asc-cpp's requirements and form. It does not adopt one thing
asc-cpp's headers do: most of their comment text is a repeated sentence that
refers the reader to "the module contract" and a brief that restates the
name (`@brief Returns the object's state contract value.`). Section 2.3
forbids that. IMCE adds section 3, which neither reference has: the
mathematics behind a numerical method is part of its documentation.

## 2. API documentation

### 2.1 What is documented

Every public declaration: file, class, struct, concept, alias, function,
enumeration and each enumerator, constant and macro. Internal namespaces are
documented with ordinary comments where a reader needs them.

### 2.2 Form

```cpp
/**
 * @file
 * @brief Upwind numerical fluxes for linear transport.
 * @ingroup imce_kernels
 */

/**
 * @brief Advances the cell averages by one upwind transport step.
 *
 * Solves @f$ \partial_t u + a\,\partial_x u = 0 @f$ on a uniform periodic
 * grid with the first-order upwind flux. Stable for
 * @f$ |a|\,\Delta t / \Delta x \le 1 @f$.
 *
 * @tparam Scalar Floating-point type of the solution.
 * @param[in] velocity Constant advection speed @f$ a @f$.
 * @param[in] dt Time step @f$ \Delta t > 0 @f$.
 * @param[in,out] cells Cell averages; overwritten with the new time level.
 *   Must be host-accessible and must outlive the call.
 * @return OK, or `kInvalidArgument` if `dt` is not positive or the CFL
 *   bound is violated; `cells` is unchanged on failure.
 * @pre `cells.size() >= 2`.
 * @note Runs on CPU and CUDA. Not safe to call concurrently on overlapping
 *   `cells`.
 * @ingroup imce_kernels
 */
```

- Blocks are `/** ... */` with `@` commands. `///<` documents an enumerator
  or a struct member on its own line.
- `@brief` is one sentence that says what the thing does or is.
- `@param` carries a direction: `[in]`, `[out]` or `[in,out]`.
- `@return` says what comes back on success and which failures are possible.
- Mathematics is written in LaTeX between `@f$` delimiters, with the same
  symbols as the document in section 3.
- Every block ends with `@ingroup imce_<layer>` or a subgroup. Groups are
  defined in `docs/api/groups.dox`.

### 2.3 Content

Write what the reader cannot see in the signature. Where they apply, a
function's block states:

1. failure behaviour, and that outputs are unchanged on failure;
2. preconditions and postconditions;
3. ownership and lifetime of everything passed in or returned;
4. where the data must live, and CPU and CUDA availability;
5. whether the call completes before it returns;
6. thread safety;
7. complexity and allocation, when callers rely on them;
8. for a numerical routine: the equation, the formal order, the stability
   condition, and the method card it belongs to.

A sentence that would be equally true of any other declaration in the file
is deleted. A brief that only restates the name is rewritten or, for a
plain accessor, kept to one line.

### 2.4 Checking

- Doxygen runs in CI with warnings as errors: no undocumented public
  symbol, no broken reference, no machine path in the output.
- Code shown in documentation lives in `examples/` and is compiled and run
  by the tests.

## 3. Mathematics

Each numerical kernel and solver has a section in
`docs/mathematics/<topic>.md`, written before the code as part of the unit's
specification:

| Part | Content |
|---|---|
| Problem | The equation, domain, data and the scale parameter |
| Method | The discretisation, written out so that it can be implemented from the text alone |
| Properties | Formal order in each variable, stability condition, conserved quantities, the limit as the scale parameter vanishes |
| Verification | The benchmark cases of `benchmarks/catalogue.json` that test each property |
| Sources | Papers with full citations, and the MdeMat or MdeCpp file the method was taken from |
| Method card | The `id` of its card |

Notation is defined once in `docs/mathematics/notation.md` and used
unchanged in the documents, the Doxygen blocks and the method cards.

## 4. Repository documents

| Document | Content | Created by |
|---|---|---|
| `README.md` | What IMCE is, how to build and test, where to read next | S2.1, kept current |
| `docs/README.md` | Index of every document below | Seed, kept current |
| `docs/GETTING_STARTED.md` | How the lead runs the repository | Seed, S4.1 |
| `docs/PLAN.md` | Goals, scope, decisions, gates | Seed, S0.2 |
| `docs/architecture/` | Modules (`modules.csv`), rules, ownership, applications, technology map | S0.2, kept current |
| `docs/roadmap/` | Build order, capacity, critical path, cut order | S0.2, each gate |
| `docs/AGENT_GUIDE.md` | How a unit runs | Seed, S4.1 |
| `docs/CODING_STANDARD.md`, this file | The standards | Seed, S1.1 |
| `docs/decisions/` | Decision records | Each deciding unit |
| `docs/architecture-rules.md` | The layer rules as tested | S3.2 |
| `docs/contracts.md` and `foundation/schemas/` | The three engine contracts | S5 |
| `docs/dependencies.json` | The accepted third-party libraries | S1.2 |
| `docs/portmap/` | Inventory and port map | S6 |
| `docs/architecture/<layer>.md` | Per layer: purpose, target and include line, dependencies, main types, failure behaviour, device support | First package of each layer |
| `docs/mathematics/notation.md` | The shared symbols | Seed as a draft, S5.1 |
| `docs/mathematics/<topic>.md` | Section 3 | K and solver packages |
| `docs/references.md` | Primary scientific references | First K package |
| `docs/performance.md` | How performance is measured and reported | F7 |
| `CHANGELOG.md` | Notable changes per release | Seed, then each release |
| `NOTICE` | Carried-over and third-party code | Every unit that copies |
| `docs/evidence/`, `docs/gates/` | Evidence per unit and per gate | Record step |

`CHANGELOG.md` has an `Unreleased` section and one section per release with
the date, under the headings Added, Changed, Fixed and Removed.

## 5. Decision records

The form of asc-cpp's records, in `docs/decisions/0000-template.md`: status
and date; Context; Options; Decision; Consequences; Verification, which
says how a test or a reviewer checks that the decision holds.

## 6. Pull requests and evidence

A pull request description has three parts:

1. **Summary**: the unit ID and what changed.
2. **Contracts**: whether public interfaces, numerical behaviour, layer
   dependencies, CPU and CUDA support, and provenance records changed, and
   the decision record if one did.
3. **Verification**: each acceptance test with its exact command, tool
   versions, totals, failures, and any skip with its justification.

## 7. Writing

- English. One `#` heading per file. Lines wrapped at 80 columns, except
  tables and links.
- Links between repository documents are relative. No absolute paths from
  anyone's machine.
- Code blocks name their language.
- A statement about results or performance says how it was obtained and
  can be reproduced from the repository.
- Comments in code say why, not what. They do not narrate history; git
  does.
