# Elliptic methods

The methods of `solvers.elliptic` (CTX-S-ELLIPTIC) for the 1D periodic
diffusion problem $-(a u')' = f$ with Dirichlet values (benchmark B,
`docs/mathematics/benchmarks.md`). Both are strategies of `Solve()` in
`solvers/elliptic/include/imce/solvers/elliptic/periodic_diffusion.h`,
which states their exact formulas, evidence and refusals.

The method card contract 0.1.0 (`contracts/schemas/0.1.0/method_card.schema.json`)
holds ODE methods only (`family` is `ode`), so these methods have no card
yet; they get one when the contract covers elliptic methods.

| Strategy | Discretisation | Design order | Evidence per quantity of interest |
|---|---|---|---|
| `kFine` | Conservative two-point flux scheme of `kernels.space` on the coefficient $a$, on $N$, $2N$ and $4N$ uniform cells | 2 | Mesh-doubling estimate against $u_\varepsilon$, with the residual bound of the algebraic error |
| `kHomogenised` | The same scheme on the effective coefficient $a^*$ (harmonic mean of one period, `kernels.multiscale`) | 2 | Mesh-doubling estimate against $u_0$, plus the model-error bound of $u_\varepsilon - u_0$; a target is met only with both |

The quantities of interest are the solution at observation points, its
mean, and the recovered gradient and flux at the points. The work counts
cover coefficient processing, assembly, the algebraic solutions, the
recoveries and the estimators.
