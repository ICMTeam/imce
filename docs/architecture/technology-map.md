# Long-term technology map (non-binding)

This page is **not binding**. It records directions of research and
where their code would belong if an approved unit ever builds it. It is
not an instruction to create modules or directories (rule R3). Module
IDs and tiers are only those in [modules.csv](modules.csv).

| Category | Directions | Ownership principle |
|---|---|---|
| Numerical computation | FD, FV, FEM, DG, spectral, characteristics, RK, BDF, IMEX, exponential integrators | Discrete operators and bases in `space`; advancing a state in `time`; quadrature and algebra separate |
| Temporal multiscale | Averaging, slow manifolds, fast–slow splitting, multiscale flow maps, multirate | Steppers in `time`; reusable model transformations in `multiscale` once consumed |
| Spatial multiscale | Homogenisation, MsFEM, HMM, LOD, domain decomposition | Bases and discretisers in `space`; effective models and independent coupling in `multiscale` or a later dedicated module |
| Reduction and coupling | Dynamical low rank, micro–macro decomposition, multifidelity, model coupling | One owner, decided by the real interface |
| Error and quality | A posteriori estimates, goal-oriented QoIs, adaptivity, structure preservation | `observe`, `estimate`; step and mesh adjustment in `time`, `space` |
| Optimisation and statistical inference | General optimisation, inverse problems, UQ, sampling | Map only |
| AI-enhanced numerics | Operator learning, surrogates, learned corrections, closures, preconditioners, data-driven reduction | In the module whose mathematical interface they implement; training in peripheral tools; no separate AI numerics library |
| Industry directions | Energy and fusion, radiation and equipment, fluids and industrial simulation; later chemistry, biology and ecosystems | Applications |

Kinetic applications beyond the release baseline (frequency-dependent
radiation, VP, VPFP, 1D/2D BGK) keep their benchmark catalogue entries
and are extensions under ADR 0011.
