# Notation

| | |
|---|---|
| Status | Draft, for the lead to correct. Fixed with ADR 0005 (CTX-CONTRACTS). |
| Used by | Documents in this folder, Doxygen blocks, the three contracts |

One set of symbols for the four mathematical families, so that a formula in a document,
a comment in a header and a field in a method card mean the same thing.
Signs and scalings that differ between papers are marked **to fix**; they
follow the references the lead names and are not decided here.

## 1. Common

| Symbol | Meaning | In contracts and code |
|---|---|---|
| $t$ | Time when present | `domain.time` |
| $x \in \Omega_x \subset \mathbb{R}^{d_x}$ | Position; $d_x \in \{1, 2\}$ in v1.0 | `domain.space` |
| $v \in \Omega_v \subset \mathbb{R}^{d_v}$ | Velocity; a direction $\Omega \in S^{d-1}$ for radiation | `domain.velocity` |
| $f(t, x, v)$ | Distribution function; $I(t, x, \Omega)$ for radiation | |
| $\boldsymbol\varepsilon=(\varepsilon_1,\ldots,\varepsilon_m)$ | Dimensionless scales, named by model and derivation. A single $\varepsilon$ denotes a specified one-scale path. | `model.scaling.scales` |
| $\langle g \rangle$ | Average of $g$ over velocity or direction with a normalised measure | |
| $\rho, u, T$ | Density, mean velocity, temperature: moments of $f$ | quantities of interest |
| $\Delta x, \Delta t$ | Mesh size $h$, time step | candidate `h`, `dt` |
| $N_x, N_v, N_t$ | Cells in space, degrees of freedom in velocity, time steps | `n_x`, `n_v`, `n_t` |
| $p$ | Polynomial degree; the formal order of a DG space is $p + 1$ | `degree` |
| $\lambda$ | CFL number, $\max \lvert v \rvert \, \Delta t / \Delta x$ | `cfl_max` |

For an ODE use $u'=F(t,u;\boldsymbol\varepsilon)$. A fast relaxation
time can impose a severe stability restriction on an explicit method.
A highly oscillatory component can instead require small steps for phase
accuracy even when amplitude is stable. Multirate systems have components
on distinct time scales. Identify decay, frequency and coupling separately.

For a steady elliptic problem use $-\nabla\cdot(A_\varepsilon\nabla u)=f$.
Document the oscillation period, coefficient bounds, contrast and the
quantity being approximated. Homogenisation requires assumptions about
the medium and observation scale. For an evolution PDE use separate
spatial and temporal scale IDs, e.g. $\varepsilon$ and $\delta$.
A coupled path lists which scales vary and their relation. Mesh $h$,
step $\Delta t$ and polynomial order belong to the candidate.

For kinetic problems use

$$
\partial_t f + \mathcal T(f) = \mathcal C_{\boldsymbol\varepsilon}(f)
  + \mathcal S(f).
$$

Transport and source terms may also depend on scales or coupled fields.
State the nondimensionalisation, reference units, collision invariants
and angular or velocity measure for each model. A scale path specifies
which components vary together and which remain fixed. On some paths
one parameter and powers of it suffice, as in the examples below.

AP concerns stability under a scale-independent restriction and
consistency of the limiting discrete scheme at fixed discretisation.
Asymptotic accuracy concerns the order retained in that limit. Uniform
accuracy requires an error estimate with order and constant independent
of scale over the declared set, for specified data, norm and time range.
Check intermediate scales against independent finite-scale references.

## 2. Radiative transfer

Grey transfer with isotropic scattering, in the diffusive scaling:

$$
\varepsilon\, \partial_t I + \Omega \cdot \nabla_x I
  = \frac{\sigma_s}{\varepsilon} \bigl( \langle I \rangle - I \bigr)
  - \varepsilon\, \sigma_a I + \varepsilon\, G .
$$

| Symbol | Meaning |
|---|---|
| $I$ | Radiation intensity |
| $\sigma_s, \sigma_a$ | Scattering and absorption coefficients |
| $G$ | Source |
| $\rho = \langle I \rangle$ | Scalar flux |

Limit as $\varepsilon \to 0$: $I \to \rho$ with
$\partial_t \rho - \nabla_x \cdot ( D\, \nabla_x \rho ) + \sigma_a \rho = G$
and $D = \langle \Omega \otimes \Omega \rangle / \sigma_s$.

Frequency-dependent transfer coupled to matter (package R2) adds the
frequency $\nu$, the material temperature $T$, the Planck function
$B(\nu, T)$, the opacity $\sigma(\nu, T)$ and the heat capacity $C_v$. Its
scaled system is **to fix** in the unit that specifies R2.

## 3. Plasma

One species in a neutralising background:

$$
\partial_t f + v \cdot \nabla_x f + q\, E \cdot \nabla_v f
  = \frac{1}{\varepsilon}\, \mathcal{Q}(f), \qquad
E = -\nabla_x \phi, \qquad
-\Delta_x \phi = q\, ( \rho - \rho_0 ) .
$$

| Symbol | Meaning |
|---|---|
| $E, \phi$ | Electric field and potential |
| $q$ | Sign of the charge, $\pm 1$: **to fix** |
| $\rho_0$ | Background density |
| $\mathcal{Q}$ | Zero for Vlasov–Poisson; the Fokker–Planck operator for Vlasov–Poisson–Fokker–Planck |

A linear Fokker–Planck operator is
$\mathcal{Q}(f) = \nabla_v \cdot ( v f + \nabla_v f )$, with the Maxwellian
$(2\pi)^{-d_v/2} \exp( -\lvert v \rvert^2 / 2 )$ as its equilibrium. The
operator, the scaling of the field term and the limit model used in IMCE
are **to fix**, following MdeMat's `docs/mathematics/` and the lead's paper.

## 4. Gas dynamics: the BGK equation

$$
\partial_t f + v \cdot \nabla_x f
  = \frac{1}{\varepsilon} \bigl( M[f] - f \bigr), \qquad
M[f](v) = \frac{\rho}{(2 \pi T)^{d_v/2}}
          \exp\!\Bigl( -\frac{\lvert v - u \rvert^2}{2 T} \Bigr) ,
$$

with the moments

$$
\rho = \int f \, dv, \qquad
\rho u = \int v f \, dv, \qquad
\tfrac{1}{2} \rho \lvert u \rvert^2 + \tfrac{d_v}{2} \rho T
  = \int \tfrac{1}{2} \lvert v \rvert^2 f \, dv .
$$

Here $\varepsilon$ is the Knudsen number. Limit as $\varepsilon \to 0$:
$f \to M[f]$, and density, momentum and energy solve the compressible Euler
equations with ratio of specific heats $\gamma = 1 + 2 / d_v$. Whether the collision
frequency also depends on $\rho$ and $T$ is **to fix**.

## 5. Errors

| Symbol | Meaning | In contracts |
|---|---|---|
| $\lVert e \rVert_{L^2} / \lVert u_{\mathrm{ref}} \rVert_{L^2}$ | Relative $L^2$ error against the reference | `relative_l2` |
| $\lVert e \rVert_{L^1} / \lVert u_{\mathrm{ref}} \rVert_{L^1}$ | Relative $L^1$ error | `relative_l1` |
| $\lVert e \rVert_{L^\infty}$ | Maximum error | `absolute_linf` |
| Observed order | $\log_2 ( e_h / e_{h/2} )$ between two resolutions | |

For each target $J_j$, record the metric, tolerance and the evidence kind
(reference error, posterior estimate, prediction or certified bound).
Identify the observed quantity, scale path and sampling or integration
rule. A sampled maximum is over its stated points. Error components
(model, temporal, spatial, velocity/angular, algebraic and splitting)
describe sources. Evidence kind describes how the error was assessed.
A statement $E_j\le\sum_k B_{jk}$ needs a common target, a decomposition
and valid stability estimates for every propagated term, including any
interaction. Without those assumptions, use a direct total assessment
or report uncertainty. Relative error needs a positive reference norm.
An interval from calibration carries its population and coverage level. A certified upper
bound cites the hypotheses and argument bounding this particular error.
