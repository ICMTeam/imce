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

The mesh-doubling estimate applies (E1) only when the coarse mesh has at
least the cells the caller states resolve the data, every observation and
algebraic bound is finite, both differences are positive, the finer one is
above the caller's floor of noise, and the observed order is within the
caller's tolerance of 2; otherwise the quantity's assessment is
unavailable, carries no number, and its target cannot be met.

The quantities of interest are the solution at observation points, its
mean, and the recovered gradient and flux at the points. The work counts
cover coefficient processing, assembly, the algebraic solutions, the
recoveries and the estimators.
