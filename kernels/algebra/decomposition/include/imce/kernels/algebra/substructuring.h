// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Non-overlapping domain decomposition (substructuring): the
 *   interface Schur complement applied matrix-free, the balancing
 *   Neumann-Neumann (BDD) preconditioner and solve, and the FETI-1 solve
 *   with the Dirichlet, lumped or no preconditioner, for substructures
 *   given by symmetric local matrices of `double` in host memory.
 *
 * Written from the mathematics (Mandel, Comm. Numer. Methods Engrg. 9,
 * 1993, for balancing; Farhat and Roux, Int. J. Numer. Methods Engrg. 32,
 * 1991, and Rixen and Farhat, Int. J. Numer. Methods Engrg. 44, 1999, for
 * FETI and its scaling; Toselli and Widlund, Domain Decomposition Methods,
 * 2005, chapters 4 and 6; for the definitions only).
 *
 * **Substructures.** Substructure @f$s@f$ has @f$n_s@f$ local unknowns with
 * global numbers @f$g_s(k) \in [0, n)@f$ (distinct) and a symmetric local
 * matrix @f$K_s@f$ (its local Neumann matrix). The assembled matrix is
 * @f$A = \sum_s R_s^T K_s R_s@f$, @f$R_s@f$ taking the entries
 * @f$g_s(0), \ldots, g_s(n_s - 1)@f$. Every global unknown belongs to at
 * least one substructure; its multiplicity @f$m@f$ is their number. The
 * interface @f$\Gamma@f$ is the set of unknowns of multiplicity at least 2,
 * numbered in increasing order of their global numbers; the others are
 * interior to their substructure. Within @f$s@f$, @f$I@f$ and
 * @f$\Gamma_s@f$ are its interior and interface unknowns, in local order.
 *
 * **Floating substructures (a decision margin).** With @f$r_s = \max_i
 * |\sum_j k_{ij}| / \max_i \sum_j |k_{ij}|@f$ (the sums in double, in
 * stored order; @f$r_s = 0@f$ for @f$K_s = 0@f$), @f$m@f$ the most stored
 * entries of a row of @f$K_s@f$ and @f$u = 2^{-53}@f$, @f$s@f$ is
 * classified floating when @f$r_s \le \tau_{lo} = \min(64\,m\,u, \tau_{hi} /
 * 2^5) = 64 \min(m, 2^{16})\,u@f$, anchored when @f$r_s \ge \tau_{hi} =
 * 2^{-26}@f$, and for @f$\tau_{lo} < r_s < \tau_{hi}@f$
 * MakeSubstructuring() fails with DecompositionFailure::kAmbiguousAnchoring;
 * the three regions are disjoint for every @f$m@f$. @f$\tau_{lo}@f$ covers
 * the rounding of an assembled matrix whose rows sum to exactly zero.
 * The classification is numerical: a classified-floating substructure is
 * treated as if its null space were the constants (scalar diffusion, where
 * a substructure that touches no Dirichlet boundary has exactly that null
 * space), whether or not @f$K_s 1 = 0@f$ holds exactly. Its Neumann solves
 * fix its last local unknown to zero: @f$K_s^+ r@f$ solves the system
 * without that row and column, which solves @f$K_s v = r@f$ exactly only
 * when @f$K_s 1 = 0@f$ and @f$1^T r = 0@f$. For an anchored substructure
 * @f$K_s^+ = K_s^{-1}@f$. A positive definite @f$K_s@f$ classified
 * floating (its smallest eigenvalue at most about @f$\tau_{lo} \|K_s\|@f$)
 * can make a positive definite input fail with kFloatingIsolated or with
 * a singular @f$G^T G@f$ (below), or perturb the solution by the error
 * that the reported residual shows.
 *
 * **Schur complement.** @f$S = \sum_s R_{\Gamma s}^T S_s R_{\Gamma s}@f$,
 * @f$S_s = K_{\Gamma\Gamma} - K_{\Gamma I} K_{II}^{-1} K_{I\Gamma}@f$,
 * applied as @f$S_s x = (K_s E x)_\Gamma@f$ with the harmonic extension
 * @f$E x = (-K_{II}^{-1} K_{I\Gamma} x, x)@f$. The interface right-hand
 * side is @f$g = b_\Gamma - \sum_s R_{\Gamma s}^T K_{\Gamma I}
 * K_{II}^{-1} b_I^{(s)}@f$, and the interior unknowns of
 * @f$s@f$ are recovered as @f$x_I = K_{II}^{-1} (b_I - K_{I\Gamma}
 * x_\Gamma)@f$.
 *
 * **Balancing (BDD).** @f$D_s@f$ is the diagonal of the reciprocal
 * multiplicities on @f$\Gamma_s@f$, so @f$\sum_s R_{\Gamma s}^T D_s
 * R_{\Gamma s} = I@f$. The coarse space @f$Z@f$ has one column
 * @f$R_{\Gamma s}^T D_s 1@f$ per floating substructure; @f$S_0 = Z^T S Z@f$
 * is factored by dense Cholesky (pivot @f$d_k \le 4\,q\,u\,(S_0)_{kk}@f$:
 * DecompositionFailure::kSingularCoarse) and @f$Q = Z S_0^{-1} Z^T@f$
 * (@f$Q = 0@f$ without a floating substructure). With @f$M_N = \sum_s
 * R_{\Gamma s}^T D_s S_s^+ D_s R_{\Gamma s}@f$, @f$S_s^+ r = (K_s^+ (0,
 * r))_\Gamma@f$, the preconditioner is @f$M = Q + (I - Q S) M_N (I - S
 * Q)@f$: symmetric (in exact arithmetic) and positive definite for
 * symmetric positive definite @f$S@f$. SolveBdd() solves @f$S x_\Gamma =
 * g@f$ by preconditioned conjugate gradients (SolveKrylov(), krylov.h) from
 * @f$x_\Gamma = 0@f$ and recovers @f$x@f$.
 *
 * **FETI-1.** One Lagrange multiplier per pair @f$(s, t)@f$, @f$s < t@f$,
 * of substructures that share an interface unknown (fully redundant),
 * ordered by the unknown and then by @f$(s, t)@f$; @f$B_s@f$ has
 * @f$+1@f$ at @f$s@f$'s copy and @f$B_t@f$ @f$-1@f$ at @f$t@f$'s, and
 * @f$B_{D,s}@f$ is @f$B_s@f$ divided by the multiplicity of the unknown.
 * The load is split as @f$f_s = D_s R_s b@f$ (@f$D_s@f$ the reciprocal
 * multiplicities). With @f$F = \sum_s B_s K_s^+ B_s^T@f$, @f$d = \sum_s
 * B_s K_s^+ f_s@f$, @f$G@f$ the columns @f$B_s 1@f$ and @f$e@f$ the sums
 * @f$1^T f_s@f$ of the floating substructures, and @f$P = I - G (G^T
 * G)^{-1} G^T@f$ (@f$G^T G@f$ by dense Cholesky as above), SolveFeti()
 * starts from @f$\lambda_0 = G (G^T G)^{-1} e@f$, solves @f$P F P \mu = P
 * (d - F \lambda_0)@f$ by preconditioned conjugate gradients from
 * @f$\mu = 0@f$ with the preconditioner @f$P M P@f$, takes @f$\lambda =
 * \lambda_0 + P \mu@f$, @f$\alpha = (G^T G)^{-1} G^T (F \lambda - d)@f$,
 * @f$u_s = K_s^+ (f_s - B_s^T \lambda) + \alpha_s 1@f$, and returns the
 * average of the copies of each unknown. @f$M = \sum_s B_{D,s} X_s
 * B_{D,s}^T@f$ with @f$X_s@f$ zero on @f$I@f$ and @f$S_s@f$
 * (FetiPreconditioner::kDirichlet) or @f$K_{\Gamma\Gamma}@f$
 * (FetiPreconditioner::kLumped) on @f$\Gamma_s@f$, or @f$M = I@f$
 * (FetiPreconditioner::kNone). MakeFetiOperator() and
 * MakeFetiPreconditioner() give @f$P F P@f$ and @f$P M P@f$ as operators.
 * When every classified-floating @f$K_s@f$ has @f$K_s 1 = 0@f$ exactly and
 * @f$A@f$ is positive definite, @f$G^T G@f$ is nonsingular (a vector
 * @f$c \ne 0@f$ with @f$G c = 0@f$ would make the piecewise constant field
 * @f$c_s@f$ on the floating substructures and 0 elsewhere a null vector of
 * @f$A@f$). Otherwise it can be singular: a Cholesky pivot of @f$G^T G@f$
 * at most @f$4\,q\,u@f$ times its diagonal entry gives
 * ErrorCode::kNumerical, @f$x@f$ unwritten.
 *
 * **Reports.** Both solves report the Krylov solve (its iterations and
 * residuals are those of the interface or dual system) and the Euclidean
 * norm of @f$b - A x@f$ of the returned @f$x@f$ (evaluated in double). They
 * write @f$x@f$ only when the Krylov solve converged.
 *
 * **Problem class.** Symmetric positive semi-definite local matrices
 * whose assembled matrix is positive definite (scalar diffusion), each
 * classified floating or anchored by the margin above. A
 * failure of a factorisation is reported as DecompositionFailure::
 * kSingularInterior (@f$K_{II}@f$), kSingularSubdomain (the Neumann
 * matrix, pinned for a floating substructure) or kSingularCoarse, with the
 * substructure; a classified-floating substructure without interface
 * unknowns as kFloatingIsolated (the assembled matrix is then singular if
 * @f$K_s 1 = 0@f$ exactly); an anchoring in the band as
 * kAmbiguousAnchoring, each with
 * ErrorCode::kNumerical (or the refusal of the factorisation, returned
 * unchanged).
 *
 * **Refusals.** MakeSubstructuring() refuses, writing nothing:
 * ErrorCode::kShape for no substructure or @f$n < 1@f$, a local matrix
 * that is not square or not of the size of its list of unknowns;
 * ErrorCode::kMemoryAccess for a local matrix not in host memory;
 * ErrorCode::kIndex for a global number outside @f$[0, n)@f$;
 * ErrorCode::kInvalidArgument for more than kMaxSubdomains substructures,
 * an empty substructure, a global number repeated in one substructure, a
 * global unknown in no substructure, a local matrix that is not exactly
 * symmetric or whose graph is not connected, or more than @f$2^{31}@f$
 * multipliers (the count of global unknowns is compared with the sum of
 * the substructure sizes before any storage of order @f$n@f$ is made).
 * The solves refuse an empty (default or moved-from) substructuring
 * (ErrorCode::kInvalidState), vectors of another size (ErrorCode::kShape)
 * or not in host memory (ErrorCode::kMemoryAccess), @f$x@f$ overlapping
 * @f$b@f$ or the report, @f$b@f$ overlapping the report, and options
 * outside their ranges (ErrorCode::kInvalidArgument), writing nothing.
 * Every matrix the methods read is a private copy: no output can overlap
 * it.
 *
 * **Determinism.** Sequential: the same input gives the same bits. No
 * parallel speed is claimed.
 *
 * **Accuracy.** Backward stable as the factorisations are; nothing is
 * claimed where an intermediate quantity overflows or underflows
 * (docs/OS.md, "Numeric domain").
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_SUBSTRUCTURING_H_
#define IMCE_KERNELS_ALGEBRA_SUBSTRUCTURING_H_

#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/domain_decomposition.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/precondition.h"

namespace imce {

/**
 * @brief One substructure: its local matrix and the global numbers of its
 *   unknowns.
 * @ingroup imce_kernels
 */
struct Substructure {
  /// @f$K_s@f$, square, of the size of `unknowns`, in host memory.
  CsrMatrix<double> matrix;
  /// @f$g_s(k)@f$ for each local unknown @f$k@f$.
  std::vector<index_t> unknowns;
};

/**
 * @brief What MakeSubstructuring() built; written only after its checks.
 * @ingroup imce_kernels
 */
struct SubstructuringReport {
  /// The failure, or kNone.
  DecompositionFailure failure = DecompositionFailure::kNone;
  /// The failing substructure, or -1.
  index_t subdomain = -1;
  /// The number of substructures.
  index_t subdomains = 0;
  /// The number @f$n@f$ of global unknowns.
  index_t unknowns = 0;
  /// The number of interface unknowns.
  index_t interface_unknowns = 0;
  /// The number of floating substructures.
  index_t floating = 0;
  /// The number of FETI multipliers.
  index_t multipliers = 0;
};

namespace internal_substructuring {
struct Data;
struct Feti;
class Access;
}  // namespace internal_substructuring

/**
 * @brief Substructures with their factorisations, the assembled matrix and
 *   the interface (see the file). Move-only; made by MakeSubstructuring().
 *   The operators and preconditioners made from it share its data, so it
 *   may be destroyed before them.
 * @ingroup imce_kernels
 */
class Substructuring {
 public:
  /**
   * @brief An empty substructuring, refused by every function.
   * @ingroup imce_kernels
   */
  Substructuring() noexcept;
  /**
   * @brief Takes the data of `other`, which becomes empty.
   * @param[in,out] other The source.
   * @ingroup imce_kernels
   */
  Substructuring(Substructuring&& other) noexcept;
  /**
   * @brief Takes the data of `other`, which becomes empty.
   * @param[in,out] other The source.
   * @return This substructuring.
   * @ingroup imce_kernels
   */
  Substructuring& operator=(Substructuring&& other) noexcept;
  /**
   * @brief Destroys this share of the data.
   * @ingroup imce_kernels
   */
  ~Substructuring();
  Substructuring(const Substructuring&) = delete;
  Substructuring& operator=(const Substructuring&) = delete;

  /**
   * @brief The number @f$n@f$ of global unknowns (0 when empty).
   * @return @f$n@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t unknowns() const noexcept;
  /**
   * @brief The number of substructures (0 when empty).
   * @return The count.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t subdomains() const noexcept;
  /**
   * @brief The global numbers of the interface unknowns, increasing.
   * @return The interface (empty when empty).
   * @ingroup imce_kernels
   */
  [[nodiscard]] std::span<const index_t> interface() const noexcept;
  /**
   * @brief The multiplicity of each global unknown.
   * @return @f$n@f$ counts (none when empty).
   * @ingroup imce_kernels
   */
  [[nodiscard]] std::span<const index_t> multiplicity() const noexcept;
  /**
   * @brief Whether substructure @f$s@f$ is floating (see the file).
   * @param[in] s @f$0 \le s <@f$ subdomains() (a precondition).
   * @return Whether it is floating.
   * @ingroup imce_kernels
   */
  [[nodiscard]] bool floating(index_t s) const noexcept;
  /**
   * @brief A copy of the assembled matrix @f$A = \sum_s R_s^T K_s R_s@f$
   *   (entries summed in the order of the substructures; an entry is
   *   stored where some @f$K_s@f$ stores it). The substructuring keeps its
   *   own copy, which no caller can reach.
   * @return @f$A@f$; ErrorCode::kInvalidState when empty;
   *   ErrorCode::kAllocation when the copy cannot be made.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Result<CsrMatrix<double>> assembled() const noexcept;

 private:
  friend class internal_substructuring::Access;
  explicit Substructuring(
      std::shared_ptr<const internal_substructuring::Data> data) noexcept;

  std::shared_ptr<const internal_substructuring::Data> data_;
};

/**
 * @brief The anchoring classes of the decision margin (see the file).
 * @ingroup imce_kernels
 */
enum class SubstructureAnchoring : std::uint8_t {
  kFloating,   ///< @f$r_s \le \tau_{lo}@f$.
  kAnchored,   ///< @f$r_s \ge \tau_{hi}@f$.
  kAmbiguous,  ///< @f$\tau_{lo} < r_s < \tau_{hi}@f$.
};

/**
 * @brief The class MakeSubstructuring() gives a local matrix by the
 *   decision margin of the file (a numerical classification; it does not
 *   decide whether @f$K_s 1 = 0@f$).
 * @param[in] k @f$K_s@f$: square, in host memory.
 * @return The class; ErrorCode::kShape when `k` is not square or has no
 *   row, ErrorCode::kMemoryAccess when it is not in host memory.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<SubstructureAnchoring> ClassifyAnchoring(
    const CsrMatrix<double>& k) noexcept;

/**
 * @brief Checks the substructures, assembles @f$A@f$, finds the interface
 *   and the floating substructures, and factors @f$K_{II}@f$ and the
 *   (pinned) Neumann matrix of each (see the file).
 * @param[in] unknowns @f$n \ge 1@f$.
 * @param[in] substructures The substructures; copied.
 * @param[out] report Null, or what was built (after the checks, also on a
 *   failure).
 * @return The substructuring, a refusal or a failure of the file.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<Substructuring> MakeSubstructuring(
    index_t unknowns, const std::vector<Substructure>& substructures,
    SubstructuringReport* report = nullptr) noexcept;

/**
 * @brief The interface Schur complement @f$S@f$ as a symmetric
 *   LinearOperator of the order of the interface, applied matrix-free (see
 *   the file); its transpose is itself. Made by MakeSchurComplement().
 * @ingroup imce_kernels
 */
class SchurComplement final : public LinearOperator<double> {
 public:
  /**
   * @brief Moves the operator.
   * @param[in,out] other The source.
   * @ingroup imce_kernels
   */
  SchurComplement(SchurComplement&& other) noexcept;
  /**
   * @brief Moves the operator.
   * @param[in,out] other The source.
   * @return This operator.
   * @ingroup imce_kernels
   */
  SchurComplement& operator=(SchurComplement&& other) noexcept;
  /**
   * @brief Destroys this share of the data.
   * @ingroup imce_kernels
   */
  ~SchurComplement() override;
  SchurComplement(const SchurComplement&) = delete;
  SchurComplement& operator=(const SchurComplement&) = delete;

 private:
  friend class internal_substructuring::Access;
  // Inline, so that every translation unit using the class instantiates
  // the virtual members of LinearOperator<double>.
  SchurComplement(std::shared_ptr<const internal_substructuring::Data> data,
                  index_t order) noexcept
      : LinearOperator<double>(order, order, MemorySpace::kHost),
        data_(std::move(data)) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, double alpha, const ReadOnlyArrayView<double, 1>& x,
      double beta, const ArrayView<double, 1>& y) const noexcept override;
  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<double, 1>& d) const noexcept override;

  std::shared_ptr<const internal_substructuring::Data> data_;
};

/**
 * @brief The Schur complement of `s`.
 * @param[in] s The substructuring.
 * @return The operator, or ErrorCode::kInvalidState when `s` is empty.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<SchurComplement> MakeSchurComplement(
    const Substructuring& s) noexcept;

/**
 * @brief The interface right-hand side @f$g@f$ of `b` (see the file).
 * @param[in] s The substructuring.
 * @param[in] b @f$n@f$ elements in host memory.
 * @param[out] g As many elements as the interface, in host memory, not
 *   overlapping @f$b@f$.
 * @return OK; the solve refusals of the file; the Status of a failed local
 *   solve (`g` then unspecified).
 * @ingroup imce_kernels
 */
[[nodiscard]] Status SchurRightHandSide(const Substructuring& s,
                                        const ReadOnlyArrayView<double, 1>& b,
                                        const ArrayView<double, 1>& g) noexcept;

/**
 * @brief The solution @f$x@f$ whose interface values are @f$x_\Gamma@f$
 *   and whose interior values solve their local systems (see the file).
 * @param[in] s The substructuring.
 * @param[in] b @f$n@f$ elements in host memory.
 * @param[in] x_interface As many elements as the interface, host memory.
 * @param[out] x @f$n@f$ elements in host memory, overlapping neither input.
 * @return OK; the solve refusals of the file; the Status of a failed local
 *   solve (`x` then unspecified).
 * @ingroup imce_kernels
 */
[[nodiscard]] Status RecoverInterior(
    const Substructuring& s, const ReadOnlyArrayView<double, 1>& b,
    const ReadOnlyArrayView<double, 1>& x_interface,
    const ArrayView<double, 1>& x) noexcept;

/**
 * @brief The balancing Neumann-Neumann preconditioner of the Schur
 *   complement (see the file). Made by MakeBdd().
 * @ingroup imce_kernels
 */
class BddPreconditioner final : public Preconditioner<double> {
 public:
  /**
   * @brief Moves the preconditioner; `other` keeps its order but no data,
   *   and its Apply() then fails with ErrorCode::kInvalidState
   *   whenever it needs the data (an Apply() with @f$\alpha = 0@f$ only
   *   scales @f$y@f$ by @f$\beta@f$, as for every LinearOperator, and
   *   returns OK).
   * @param[in,out] other The source.
   * @ingroup imce_kernels
   */
  BddPreconditioner(BddPreconditioner&& other) noexcept;
  /**
   * @brief Moves the preconditioner (as the move constructor).
   * @param[in,out] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  BddPreconditioner& operator=(BddPreconditioner&& other) noexcept;
  /**
   * @brief Destroys this share of the data.
   * @ingroup imce_kernels
   */
  ~BddPreconditioner() override;
  BddPreconditioner(const BddPreconditioner&) = delete;
  BddPreconditioner& operator=(const BddPreconditioner&) = delete;

 private:
  friend class internal_substructuring::Access;
  // Inline, so that every translation unit using the class instantiates
  // the virtual members of Preconditioner<double>.
  BddPreconditioner(std::shared_ptr<const internal_substructuring::Data> data,
                    index_t order) noexcept
      : Preconditioner<double>(order), data_(std::move(data)) {}

  [[nodiscard]] Status Solve(const double* x,
                             double* z) const noexcept override;

  std::shared_ptr<const internal_substructuring::Data> data_;
};

/**
 * @brief The BDD preconditioner of `s`.
 * @param[in] s The substructuring.
 * @return The preconditioner, or ErrorCode::kInvalidState when `s` is
 *   empty.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<BddPreconditioner> MakeBdd(
    const Substructuring& s) noexcept;

/**
 * @brief The preconditioners of the FETI-1 dual system (see the file).
 * @ingroup imce_kernels
 */
enum class FetiPreconditioner : std::uint8_t {
  kDirichlet,  ///< @f$X_s = S_s@f$ on the interface.
  kLumped,     ///< @f$X_s = K_{\Gamma\Gamma}@f$ on the interface.
  kNone,       ///< @f$M = I@f$.
};

/**
 * @brief The projected FETI-1 operator @f$P F P@f$ on the @f$\ell@f$
 *   multipliers (see the file), symmetric; its transpose is itself. Made
 *   by MakeFetiOperator().
 * @ingroup imce_kernels
 */
class FetiOperator final : public LinearOperator<double> {
 public:
  /**
   * @brief Moves the operator; `other` keeps its order but no data, and
   *   its Apply() and Diagonal() then fail with ErrorCode::kInvalidState
   *   whenever they need the data (an Apply() with @f$\alpha = 0@f$ only
   *   scales @f$y@f$ by @f$\beta@f$, as for every LinearOperator, and
   *   returns OK).
   * @param[in,out] other The source.
   * @ingroup imce_kernels
   */
  FetiOperator(FetiOperator&& other) noexcept;
  /**
   * @brief Moves the operator (as the move constructor).
   * @param[in,out] other The source.
   * @return This operator.
   * @ingroup imce_kernels
   */
  FetiOperator& operator=(FetiOperator&& other) noexcept;
  /**
   * @brief Destroys this share of the data.
   * @ingroup imce_kernels
   */
  ~FetiOperator() override;
  FetiOperator(const FetiOperator&) = delete;
  FetiOperator& operator=(const FetiOperator&) = delete;

 private:
  friend class internal_substructuring::Access;
  // Inline, so that every translation unit using the class instantiates
  // the virtual members of LinearOperator<double>.
  FetiOperator(std::shared_ptr<const internal_substructuring::Feti> feti,
               index_t order) noexcept
      : LinearOperator<double>(order, order, MemorySpace::kHost),
        feti_(std::move(feti)) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, double alpha, const ReadOnlyArrayView<double, 1>& x,
      double beta, const ArrayView<double, 1>& y) const noexcept override;
  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<double, 1>& d) const noexcept override;

  std::shared_ptr<const internal_substructuring::Feti> feti_;
};

/**
 * @brief The projected FETI-1 preconditioner @f$P M P@f$ (see the file)
 *   with @f$M@f$ the Dirichlet, lumped or identity preconditioner. Made by
 *   MakeFetiPreconditioner().
 * @ingroup imce_kernels
 */
class FetiProjectedPreconditioner final : public Preconditioner<double> {
 public:
  /**
   * @brief Moves the preconditioner; `other` keeps its order but no data,
   *   and its Apply() then fails with ErrorCode::kInvalidState
   *   whenever it needs the data (an Apply() with @f$\alpha = 0@f$ only
   *   scales @f$y@f$ by @f$\beta@f$, as for every LinearOperator, and
   *   returns OK).
   * @param[in,out] other The source.
   * @ingroup imce_kernels
   */
  FetiProjectedPreconditioner(FetiProjectedPreconditioner&& other) noexcept;
  /**
   * @brief Moves the preconditioner (as the move constructor).
   * @param[in,out] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  FetiProjectedPreconditioner& operator=(
      FetiProjectedPreconditioner&& other) noexcept;
  /**
   * @brief Destroys this share of the data.
   * @ingroup imce_kernels
   */
  ~FetiProjectedPreconditioner() override;
  FetiProjectedPreconditioner(const FetiProjectedPreconditioner&) = delete;
  FetiProjectedPreconditioner& operator=(const FetiProjectedPreconditioner&) =
      delete;

 private:
  friend class internal_substructuring::Access;
  // Inline, so that every translation unit using the class instantiates
  // the virtual members of Preconditioner<double>.
  FetiProjectedPreconditioner(
      std::shared_ptr<const internal_substructuring::Feti> feti,
      index_t order) noexcept
      : Preconditioner<double>(order), feti_(std::move(feti)) {}

  [[nodiscard]] Status Solve(const double* x,
                             double* z) const noexcept override;

  std::shared_ptr<const internal_substructuring::Feti> feti_;
};

/**
 * @brief The projected FETI-1 operator of `s`.
 * @param[in] s The substructuring.
 * @return The operator; ErrorCode::kInvalidState when `s` is empty;
 *   ErrorCode::kNumerical when @f$G^T G@f$ is singular (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<FetiOperator> MakeFetiOperator(
    const Substructuring& s) noexcept;

/**
 * @brief The projected FETI-1 preconditioner `kind` of `s`.
 * @param[in] s The substructuring.
 * @param[in] kind The preconditioner.
 * @return The preconditioner; ErrorCode::kInvalidState when `s` is empty;
 *   ErrorCode::kInvalidArgument for a `kind` outside the enumerators;
 *   ErrorCode::kNumerical when @f$G^T G@f$ is singular (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<FetiProjectedPreconditioner> MakeFetiPreconditioner(
    const Substructuring& s, FetiPreconditioner kind) noexcept;

/**
 * @brief The options of SolveBdd() and SolveFeti().
 * @ingroup imce_kernels
 */
struct SubstructuringSolveOptions {
  /// @f$\tau_r@f$ of the Krylov solve (zero or in @f$[2^{-500},
  /// 2^{500}]@f$).
  double relative_tolerance = 1e-8;
  /// The most Krylov iterations, @f$\ge 0@f$.
  std::int64_t max_iterations = 1000;
  /// The FETI preconditioner; SolveBdd() requires kDirichlet (unused).
  FetiPreconditioner preconditioner = FetiPreconditioner::kDirichlet;
};

/**
 * @brief What SolveBdd() or SolveFeti() did; written after the checks.
 * @ingroup imce_kernels
 */
struct SubstructuringSolveReport {
  /// The Krylov solve of the interface (BDD) or dual (FETI) system.
  KrylovReport krylov;
  /// @f$\|b - A x\|_2@f$ of the returned @f$x@f$ (NaN when none).
  double residual_norm = std::numeric_limits<double>::quiet_NaN();
};

/**
 * @brief Solves @f$A x = b@f$ by BDD-preconditioned conjugate gradients on
 *   the interface (see the file).
 * @param[in] s The substructuring.
 * @param[in] b @f$n@f$ elements in host memory.
 * @param[out] x @f$n@f$ elements in host memory; written only on success.
 * @param[in] options The tolerance and iteration limit.
 * @param[out] report What was done.
 * @return OK when the Krylov solve converged; the refusals of the file;
 *   the Status of SolveKrylov() or of a failed local solve.
 * @ingroup imce_kernels
 */
[[nodiscard]] Status SolveBdd(const Substructuring& s,
                              const ReadOnlyArrayView<double, 1>& b,
                              const ArrayView<double, 1>& x,
                              const SubstructuringSolveOptions& options,
                              SubstructuringSolveReport& report) noexcept;

/**
 * @brief Solves @f$A x = b@f$ by FETI-1 (see the file).
 * @param[in] s The substructuring.
 * @param[in] b @f$n@f$ elements in host memory.
 * @param[out] x @f$n@f$ elements in host memory; written only on success.
 * @param[in] options The tolerance, iteration limit and preconditioner.
 * @param[out] report What was done.
 * @return OK when the Krylov solve converged; the refusals of the file;
 *   ErrorCode::kNumerical for a singular @f$G^T G@f$; the Status of
 *   SolveKrylov() or of a failed local solve.
 * @ingroup imce_kernels
 */
[[nodiscard]] Status SolveFeti(const Substructuring& s,
                               const ReadOnlyArrayView<double, 1>& b,
                               const ArrayView<double, 1>& x,
                               const SubstructuringSolveOptions& options,
                               SubstructuringSolveReport& report) noexcept;

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_SUBSTRUCTURING_H_
