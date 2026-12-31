// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Overlapping domain decomposition: partitions of the unknowns of a
 *   sparse matrix into subdomains, their overlap, and the additive,
 *   restricted additive and optimised restricted additive Schwarz
 *   preconditioners with an optional coarse space, for square CSR matrices
 *   of `double` in host memory.
 *
 * Written from the mathematics (Smith, Bjorstad and Gropp, Domain
 * Decomposition, 1996; Toselli and Widlund, Domain Decomposition Methods,
 * 2005, chapters 1 to 3; Cai and Sarkis, SIAM J. Sci. Comput. 21, 1999,
 * for the restricted method; St-Cyr, Gander and Thomas, SIAM J. Sci.
 * Comput. 29, 2007, for the optimised one; Nicolaides, SIAM J. Numer.
 * Anal. 24, 1987, for the coarse space; Dolean, Jolivet and Nataf, An
 * Introduction to Domain Decomposition Methods, 2015, chapters 1, 2 and 4;
 * for the definitions only).
 *
 * **Graph.** The graph of a square matrix A has a vertex per unknown and an
 * edge @f$\{i, j\}@f$, @f$i \ne j@f$, when @f$a_{ij} \ne 0@f$ or
 * @f$a_{ji} \ne 0@f$ is stored (an explicit zero counts as absent).
 *
 * **Partition.** MakeSubdomainPartition() takes an owner for every unknown,
 * the subdomain @f$s \in \{0, \ldots, p - 1\}@f$ that owns it. The unknowns
 * owned by @f$s@f$ form its core @f$\Omega_s^0@f$; the cores are disjoint
 * and cover the unknowns. Each core must be non-empty and connected in the
 * graph. The overlap @f$\delta \ge 0@f$ grows each core by graph layers:
 * @f$\Omega_s^{k+1}@f$ is @f$\Omega_s^k@f$ with every neighbour of its
 * unknowns, and @f$\Omega_s = \Omega_s^\delta@f$. The multiplicity of an
 * unknown is the number of subdomains @f$\Omega_s@f$ that contain it.
 * GridPartition() and CoordinateBisection() make owners: boxes of a tensor
 * grid, and recursive coordinate bisection of points.
 *
 * **Restrictions.** @f$R_s@f$ takes the entries of a vector on
 * @f$\Omega_s@f$ (in increasing order of the unknowns); @f$\tilde R_s@f$
 * takes the same entries and zeroes those not owned by @f$s@f$. So
 * @f$\sum_s \tilde R_s^T R_s = I@f$ exactly and @f$\sum_s R_s^T R_s@f$ is
 * the diagonal matrix of the multiplicities.
 *
 * **Local matrices.** @f$A_s = R_s A R_s^T@f$. The optimised method
 * replaces it by @f$B_s = A_s - (1 - \theta)\,T_s@f$ with
 * @f$T_s = \mathrm{diag}(t_k)@f$, @f$t_k = \sum_{j \notin \Omega_s}
 * |a_{kj}|@f$: the couplings that the subdomain drops are moved to its
 * diagonal with the weight @f$1 - \theta@f$, a Robin transmission
 * condition between the Dirichlet condition (@f$\theta = 1@f$, the
 * restricted method) and a Neumann condition (@f$\theta = 0@f$, refused:
 * singular for a floating subdomain). Each local matrix is factored by
 * FactorSparse() (sparse_direct.h, automatic choice, minimum degree), and
 * every local solve is that factorisation's Solve(), with its
 * backward-error check.
 *
 * **One-level preconditioners.**
 * - SchwarzMethod::kAdditive: @f$M_1 = \sum_s R_s^T A_s^{-1} R_s@f$,
 *   symmetric and positive definite for a symmetric positive definite A
 *   (preconditioned conjugate gradients).
 * - SchwarzMethod::kRestricted: @f$M_1 = \sum_s \tilde R_s^T A_s^{-1}
 *   R_s@f$, in general not symmetric for @f$\delta > 0@f$ (GMRES).
 * - SchwarzMethod::kOptimizedRestricted: @f$M_1 = \sum_s \tilde R_s^T
 *   B_s^{-1} R_s@f$ (GMRES).
 *
 * **Coarse space.** The Nicolaides space of the cores: @f$Z@f$ has one
 * column per subdomain, @f$Z_{is} = 1@f$ when @f$s@f$ owns @f$i@f$ and 0
 * otherwise, so @f$\sum_s Z_{is} = 1@f$. @f$A_0 = Z^T A Z@f$ (its entry
 * @f$(s, t)@f$ the sum of the @f$a_{ij}@f$ with @f$i@f$ owned by @f$s@f$
 * and @f$j@f$ by @f$t@f$) is factored by dense Cholesky, and
 * @f$Q = Z A_0^{-1} Z^T@f$. A pivot @f$d_k \le 4\,p\,u\,(A_0)_{kk}@f$
 * (@f$u@f$ the unit roundoff) is reported as DecompositionFailure::
 * kSingularCoarse.
 * - SchwarzCoarse::kNone: @f$M = M_1@f$.
 * - SchwarzCoarse::kAdditive: @f$M = Q + M_1@f$.
 * - SchwarzCoarse::kBalanced: @f$M = Q + (I - Q A) M_1 (I - A Q)@f$,
 *   applied as @f$w = Q x@f$, @f$y = M_1 (x - A w)@f$, @f$z = w + y - Q A
 *   y@f$.
 * With the additive method both coarse corrections keep the preconditioner
 * symmetric (in exact arithmetic) and positive definite for a symmetric
 * positive definite A.
 *
 * **Problem class.** Symmetric positive definite A (the restricted methods
 * also accept others for GMRES; nothing is claimed for them). A failure of
 * a local factorisation is reported as DecompositionFailure::
 * kSingularSubdomain with the subdomain, and the factorisation's Status is
 * returned.
 *
 * **Refusals.** A matrix not in host memory: ErrorCode::kMemoryAccess; not
 * square, or an owner list or partition of another size:
 * ErrorCode::kShape; an owner outside @f$[0, p)@f$: ErrorCode::kIndex;
 * @f$p@f$ outside @f$[1, 4096]@f$, an empty or disconnected core, an
 * overlap outside @f$[0, 64]@f$, options outside their enumerators or
 * ranges, or a @f$\theta \ne 1@f$ with a method that does not use it:
 * ErrorCode::kInvalidArgument. A refusal writes nothing.
 *
 * **Determinism.** Every setup and application is sequential, in the order
 * of the subdomains and unknowns: the same input gives the same bits.
 * Nothing is claimed about parallel speed: the algorithm runs serially.
 *
 * **Accuracy.** Backward stable as the local and coarse factorisations
 * are; nothing is claimed where an intermediate quantity overflows or
 * underflows (docs/OS.md, "Numeric domain").
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_DOMAIN_DECOMPOSITION_H_
#define IMCE_KERNELS_ALGEBRA_DOMAIN_DECOMPOSITION_H_

#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/precondition.h"

namespace imce {

/**
 * @brief The most subdomains of a partition.
 * @ingroup imce_kernels
 */
inline constexpr index_t kMaxSubdomains = 4096;

/**
 * @brief The largest overlap @f$\delta@f$, in graph layers.
 * @ingroup imce_kernels
 */
inline constexpr index_t kMaxOverlap = 64;

namespace internal_domain_decomposition {
struct SchwarzData;
class Access;
}  // namespace internal_domain_decomposition

/**
 * @brief Owners of the points of a tensor grid, in boxes: the point
 *   @f$(i_0, \ldots, i_{d-1})@f$, numbered @f$i_0 + N_0 (i_1 + N_1
 *   i_2)@f$, belongs to the box @f$b_k = \lfloor i_k p_k / N_k \rfloor@f$
 *   in each direction, numbered @f$b_0 + p_0 (b_1 + p_1 b_2)@f$.
 * @param[in] points @f$N_k \ge 1@f$, one per direction, @f$1 \le d \le 3@f$.
 * @param[in] parts @f$1 \le p_k \le N_k@f$, as many as `points`, with
 *   @f$\prod p_k \le@f$ kMaxSubdomains.
 * @return The owner of each of the @f$\prod N_k@f$ points;
 *   ErrorCode::kShape for @f$d@f$ outside @f$[1, 3]@f$ or the two of
 *   different sizes; ErrorCode::kInvalidArgument for a count outside its
 *   range, or @f$\prod N_k > 2^{31}@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<std::vector<index_t>> GridPartition(
    std::span<const index_t> points, std::span<const index_t> parts) noexcept;

/**
 * @brief Owners of points by recursive coordinate bisection: a set of
 *   points to be split into @f$q > 1@f$ parts is sorted along the axis of
 *   its largest extent (the first of equal ones; ties by point number),
 *   the first @f$\lfloor m \lfloor q/2 \rfloor / q \rfloor@f$ of its
 *   @f$m@f$ points get the first @f$\lfloor q/2 \rfloor@f$ parts and the
 *   others the remaining ones, recursively. Every part receives at least
 *   one point.
 * @param[in] coordinates @f$n \cdot d@f$ values, point by point.
 * @param[in] dimension @f$d \in \{1, 2, 3\}@f$.
 * @param[in] parts @f$1 \le p \le \min(n,@f$ kMaxSubdomains @f$)@f$.
 * @return The owner of each point; ErrorCode::kShape for a coordinate
 *   count that is not a multiple of @f$d@f$ or @f$n > 2^{31}@f$;
 *   ErrorCode::kInvalidArgument for @f$d@f$ or @f$p@f$ outside their
 *   ranges or a coordinate that is not finite or not in the numeric domain
 *   (zero or of magnitude in @f$[2^{-500}, 2^{500}]@f$).
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<std::vector<index_t>> CoordinateBisection(
    std::span<const double> coordinates, int dimension, index_t parts) noexcept;

/**
 * @brief Subdomains of the unknowns of a matrix: the owners, the cores,
 *   the overlapping subdomains and the multiplicities (see the file).
 *   Made by MakeSubdomainPartition(); copyable.
 * @ingroup imce_kernels
 */
class SubdomainPartition {
 public:
  /**
   * @brief An empty partition (no unknown, no subdomain).
   * @ingroup imce_kernels
   */
  SubdomainPartition() noexcept = default;

  /**
   * @brief The number @f$n@f$ of unknowns.
   * @return @f$n@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t unknowns() const noexcept {
    return static_cast<index_t>(owner_.size());
  }
  /**
   * @brief The number @f$p@f$ of subdomains.
   * @return @f$p@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t subdomains() const noexcept {
    return static_cast<index_t>(offsets_.empty() ? 0 : offsets_.size() - 1);
  }
  /**
   * @brief The overlap @f$\delta@f$.
   * @return @f$\delta@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t overlap() const noexcept { return overlap_; }
  /**
   * @brief The owner of every unknown.
   * @return @f$n@f$ subdomain numbers.
   * @ingroup imce_kernels
   */
  [[nodiscard]] std::span<const index_t> owner() const noexcept {
    return owner_;
  }
  /**
   * @brief The unknowns of @f$\Omega_s@f$, in increasing order.
   * @param[in] s A subdomain, @f$0 \le s < p@f$ (a precondition).
   * @return The unknowns.
   * @ingroup imce_kernels
   */
  [[nodiscard]] std::span<const index_t> subdomain(index_t s) const noexcept {
    const auto first = static_cast<std::size_t>(offsets_[s]);
    const auto last = static_cast<std::size_t>(offsets_[s + 1]);
    return std::span<const index_t>(members_).subspan(first, last - first);
  }
  /**
   * @brief The multiplicity of every unknown.
   * @return @f$n@f$ counts, each at least 1.
   * @ingroup imce_kernels
   */
  [[nodiscard]] std::span<const index_t> multiplicity() const noexcept {
    return multiplicity_;
  }

 private:
  friend class internal_domain_decomposition::Access;

  std::vector<index_t> owner_;
  std::vector<index_t> offsets_;
  std::vector<index_t> members_;
  std::vector<index_t> multiplicity_;
  index_t overlap_ = 0;
};

/**
 * @brief Partitions the unknowns of `a` into the cores given by `owner`
 *   and grows them by `overlap` graph layers (see the file).
 * @param[in] a A square CSR matrix in host memory; only its graph is read.
 * @param[in] owner The owner of each of the @f$n@f$ unknowns.
 * @param[in] subdomains @f$p \in [1,@f$ kMaxSubdomains @f$]@f$.
 * @param[in] overlap @f$\delta \in [0,@f$ kMaxOverlap @f$]@f$.
 * @return The partition, or a refusal of the file (an empty core and a
 *   disconnected core are refused with ErrorCode::kInvalidArgument, naming
 *   the subdomain in the message).
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<SubdomainPartition> MakeSubdomainPartition(
    const CsrMatrix<double>& a, std::span<const index_t> owner,
    index_t subdomains, index_t overlap) noexcept;

/**
 * @brief The one-level Schwarz methods (see the file).
 * @ingroup imce_kernels
 */
enum class SchwarzMethod : std::uint8_t {
  kAdditive,             ///< @f$\sum_s R_s^T A_s^{-1} R_s@f$.
  kRestricted,           ///< @f$\sum_s \tilde R_s^T A_s^{-1} R_s@f$.
  kOptimizedRestricted,  ///< @f$\sum_s \tilde R_s^T B_s^{-1} R_s@f$.
};

/**
 * @brief How the coarse space enters (see the file).
 * @ingroup imce_kernels
 */
enum class SchwarzCoarse : std::uint8_t {
  kNone,      ///< One level.
  kAdditive,  ///< @f$Q + M_1@f$.
  kBalanced,  ///< @f$Q + (I - QA) M_1 (I - AQ)@f$.
};

/**
 * @brief The options of MakeSchwarz().
 * @ingroup imce_kernels
 */
struct SchwarzOptions {
  /// The one-level method.
  SchwarzMethod method = SchwarzMethod::kAdditive;
  /// The coarse correction.
  SchwarzCoarse coarse = SchwarzCoarse::kNone;
  /// @f$\theta \in [2^{-500}, 1]@f$ of SchwarzMethod::kOptimizedRestricted;
  /// the other methods require 1.
  double robin_weight = 1.0;
};

/**
 * @brief What failed in MakeSchwarz() or MakeSubstructuring().
 * @ingroup imce_kernels
 */
enum class DecompositionFailure : std::uint8_t {
  kNone,                ///< Nothing.
  kSingularSubdomain,   ///< A local factorisation failed.
  kSingularCoarse,      ///< The coarse matrix is not positive definite.
  kSingularInterior,    ///< Substructuring: @f$K_{II}@f$ failed.
  kFloatingIsolated,    ///< Substructuring: a floating substructure has
                        ///< no interface unknown.
  kAmbiguousAnchoring,  ///< Substructuring: @f$r_s@f$ lies strictly
                        ///< between the floating and anchored bounds.
};

/**
 * @brief What MakeSchwarz() built; written only after its checks.
 * @ingroup imce_kernels
 */
struct SchwarzReport {
  /// The failure, or kNone.
  DecompositionFailure failure = DecompositionFailure::kNone;
  /// The failing subdomain, or -1.
  index_t subdomain = -1;
  /// The number @f$p@f$ of subdomains.
  index_t subdomains = 0;
  /// The number @f$n@f$ of unknowns.
  index_t unknowns = 0;
  /// @f$\sum_s |\Omega_s|@f$.
  index_t subdomain_unknowns = 0;
  /// The order of @f$A_0@f$ (@f$p@f$, or 0 without a coarse space).
  index_t coarse_order = 0;
  /// The stored entries of the local factors, summed.
  index_t factor_entries = 0;
};

/**
 * @brief A Schwarz preconditioner @f$M \approx A^{-1}@f$ (see the file).
 *   Move-only; made by MakeSchwarz(); owns copies of everything it uses.
 * @ingroup imce_kernels
 */
class SchwarzPreconditioner final : public Preconditioner<double> {
 public:
  /**
   * @brief Takes the data of `other`, which keeps its order but no data:
   *   its Apply() and Diagonal() then fail with ErrorCode::kInvalidState
   *   whenever they need the data (an Apply() with @f$\alpha = 0@f$ only
   *   scales @f$y@f$ by @f$\beta@f$, as for every LinearOperator, and
   *   returns OK).
   * @param[in,out] other The source.
   * @ingroup imce_kernels
   */
  SchwarzPreconditioner(SchwarzPreconditioner&& other) noexcept;
  /**
   * @brief Takes the data of `other`, which keeps its order but no data
   *   (as for the move constructor).
   * @param[in,out] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  SchwarzPreconditioner& operator=(SchwarzPreconditioner&& other) noexcept;
  /**
   * @brief Destroys the preconditioner.
   * @ingroup imce_kernels
   */
  ~SchwarzPreconditioner() override;
  SchwarzPreconditioner(const SchwarzPreconditioner&) = delete;
  SchwarzPreconditioner& operator=(const SchwarzPreconditioner&) = delete;

 private:
  friend class internal_domain_decomposition::Access;

  // Inline, so that every translation unit using the class instantiates
  // the virtual members of Preconditioner<double>.
  SchwarzPreconditioner(
      std::shared_ptr<const internal_domain_decomposition::SchwarzData> data,
      index_t order) noexcept
      : Preconditioner<double>(order), data_(std::move(data)) {}

  [[nodiscard]] Status Solve(const double* x,
                             double* z) const noexcept override;

  std::shared_ptr<const internal_domain_decomposition::SchwarzData> data_;
};

/**
 * @brief Builds the Schwarz preconditioner of `a` on `partition` (see the
 *   file).
 * @param[in] a The square CSR matrix in host memory whose graph made
 *   `partition` (a precondition); copied.
 * @param[in] partition The subdomains, with @f$n@f$ unknowns.
 * @param[in] options The method, the coarse correction and @f$\theta@f$.
 * @param[out] report Null, or what was built (written after the checks,
 *   also on a failure).
 * @return The preconditioner; a refusal of the file; or, with the report's
 *   failure set, the Status of a failed local factorisation or
 *   ErrorCode::kNumerical for a singular coarse matrix.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<SchwarzPreconditioner> MakeSchwarz(
    const CsrMatrix<double>& a, const SubdomainPartition& partition,
    const SchwarzOptions& options, SchwarzReport* report = nullptr) noexcept;

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_DOMAIN_DECOMPOSITION_H_
