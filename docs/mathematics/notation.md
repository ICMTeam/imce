# Notation

| | |
|---|---|
| Status | Draft, for the lead to correct. Fixed with ADR 0005 (unit S5.1). |
| Used by | Documents in this folder, Doxygen blocks, the three contracts |

One set of symbols for the three domains, so that a formula in a document,
a comment in a header and a field in a method card mean the same thing.
Signs and scalings that differ between papers are marked **to fix**; they
follow the references the lead names and are not decided here.

## 1. Common

| Symbol | Meaning | In contracts and code |
|---|---|---|
| $t$ | Time | `time` |
| $x \in \Omega_x \subset \mathbb{R}^{d_x}$ | Position; $d_x \in \{1, 2\}$ in v1.0 | `domain.space` |
| $v \in \Omega_v \subset \mathbb{R}^{d_v}$ | Velocity; a direction $\Omega \in S^{d-1}$ for radiation | `domain.velocity` |
| $f(t, x, v)$ | Distribution function; $I(t, x, \Omega)$ for radiation | |
| $\varepsilon$ | Scale parameter: Knudsen number, inverse optical thickness, or inverse collisionality | `model.scale_parameter` |
| $\langle g \rangle$ | Average of $g$ over velocity or direction with a normalised measure | |
| $\rho, u, T$ | Density, mean velocity, temperature: moments of $f$ | quantities of interest |
| $\Delta x, \Delta t$ | Mesh size, time step | `dt` |
| $N_x, N_v, N_t$ | Cells in space, degrees of freedom in velocity, time steps | `n_x`, `n_v`, `n_t` |
| $p$ | Polynomial degree; the formal order of a DG space is $p + 1$ | `degree` |
| $\lambda$ | CFL number, $\max \lvert v \rvert \, \Delta t / \Delta x$ | `cfl_max` |

Every model of v1.0 has the form

$$
\partial_t f + \frac{1}{\varepsilon^{a}}\, \mathcal{T} f
  = \frac{1}{\varepsilon^{b}}\, \mathcal{Q}(f) + S ,
$$

with a transport operator $\mathcal{T}$, a collision operator
$\mathcal{Q}$ and a source $S$. The pair $(a, b)$ is the scaling:
$(0, 1)$ is the hyperbolic scaling, whose limit as $\varepsilon \to 0$ is a
system of conservation laws; $(1, 2)$ is the diffusive scaling, whose limit
is a diffusion equation. A method is asymptotic-preserving if, for fixed
mesh, it becomes a consistent scheme for that limit as $\varepsilon \to 0$.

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
