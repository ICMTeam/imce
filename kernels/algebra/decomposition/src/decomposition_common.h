// SPDX-License-Identifier: Apache-2.0
// Helpers shared by domain_decomposition.cc and substructuring.cc (not
// installed): raw access to CSR matrices, CSR construction from vectors,
// views over std::vector storage, a dense Cholesky factorisation, local
// sparse solves and the graph of a matrix.
#ifndef IMCE_KERNELS_ALGEBRA_DECOMPOSITION_SRC_DECOMPOSITION_COMMON_H_
#define IMCE_KERNELS_ALGEBRA_DECOMPOSITION_SRC_DECOMPOSITION_COMMON_H_

#include <cstddef>
#include <limits>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/sparse_direct.h"

namespace imce::internal_decomposition_common {

/// The unit roundoff u of double (epsilon / 2).
inline constexpr double kUnitRoundoff =
    std::numeric_limits<double>::epsilon() / 2.0;

/// Raw host pointers of a square CSR matrix of order n.
struct Csr {
  index_t n = 0;
  const index_t* offsets = nullptr;
  const index_t* columns = nullptr;
  const double* values = nullptr;
};

/// The raw arrays of `a` (an empty matrix gives n = 0 and no pointers).
[[nodiscard]] Csr RawCsr(const CsrMatrix<double>& a) noexcept;

/// A CSR matrix in host memory from row offsets, columns (strictly
/// increasing within each row) and values.
[[nodiscard]] Result<CsrMatrix<double>> MakeHostCsr(
    index_t rows, const std::vector<index_t>& offsets,
    const std::vector<index_t>& columns,
    const std::vector<double>& values) noexcept;

/// A contiguous host view of `size` elements of `data`.
[[nodiscard]] ArrayView<double, 1> HostView(double* data,
                                            index_t size) noexcept;

/// y = A x for a square CSR matrix (x and y of order n, distinct).
void Multiply(const Csr& a, const double* x, double* y) noexcept;

/// The graph of A: for each unknown its neighbours j != i with a stored
/// nonzero a_ij or a_ji, in increasing order (offsets and lists).
struct Graph {
  std::vector<index_t> offsets;
  std::vector<index_t> neighbours;
};

/// The graph of `a` (see Graph).
[[nodiscard]] Graph MakeGraph(const Csr& a) noexcept;

/// Whether the vertices `members` (any order, distinct, in [0, n)) are
/// connected in `graph`; `mark` has n elements, all false, and is left so.
[[nodiscard]] bool Connected(const Graph& graph,
                             const std::vector<index_t>& members,
                             std::vector<char>& mark) noexcept;

/// A dense Cholesky factorisation of a symmetric matrix of order q,
/// A = L L^T, with the pivot test d_k <= 4 q u a_kk of the multigrid
/// coarse solve.
class DenseCholesky {
 public:
  /// Factors the row-major q x q matrix `a`; returns the first failing
  /// pivot, or -1 on success.
  [[nodiscard]] index_t Factor(index_t q, std::vector<double> a) noexcept;
  /// Overwrites x (q elements) by A^{-1} x.
  void Solve(double* x) const noexcept;
  /// The order q.
  [[nodiscard]] index_t order() const noexcept { return q_; }

 private:
  index_t q_ = 0;
  std::vector<double> l_;
};

/// x = F^{-1} b for a sparse factorisation of order m, through vectors
/// of m elements (b and x distinct); the Status of its Solve().
[[nodiscard]] Status LocalSolve(const SparseFactorization& f,
                                std::vector<double>& b,
                                std::vector<double>& x) noexcept;

/// The submatrix of `a` on the rows and columns `keep` (increasing local
/// numbers of a), renumbered 0..|keep|-1; `position` has n elements, all
/// -1, and is left so.
[[nodiscard]] Result<CsrMatrix<double>> Submatrix(
    const Csr& a, const std::vector<index_t>& keep,
    std::vector<index_t>& position) noexcept;

}  // namespace imce::internal_decomposition_common

#endif  // IMCE_KERNELS_ALGEBRA_DECOMPOSITION_SRC_DECOMPOSITION_COMMON_H_
