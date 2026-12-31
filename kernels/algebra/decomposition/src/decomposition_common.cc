// SPDX-License-Identifier: Apache-2.0
#include "decomposition_common.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/sparse_direct.h"

namespace imce::internal_decomposition_common {

namespace {

template <class T>
Result<Array<T, 1>> HostArrayOf(const std::vector<T>& v) noexcept {
  Result<Extents<1>> extents = MakeExtents(static_cast<index_t>(v.size()));
  if (!extents.ok()) {
    return extents.status();
  }
  Result<Array<T, 1>> made = CreateArray<T, 1>(MemorySpace::kHost, *extents);
  if (!made.ok()) {
    return made.status();
  }
  T* const out = made->view().data();
  for (std::size_t i = 0; i < v.size(); ++i) {
    out[i] = v[i];
  }
  return made;
}

}  // namespace

Csr RawCsr(const CsrMatrix<double>& a) noexcept {
  if (a.row_offsets().extent(0) == 0) {
    return Csr{};
  }
  return Csr{a.rows(), a.row_offsets().data(), a.col_indices().data(),
             a.values().data()};
}

Result<CsrMatrix<double>> MakeHostCsr(
    index_t rows, const std::vector<index_t>& offsets,
    const std::vector<index_t>& columns,
    const std::vector<double>& values) noexcept {
  Result<Array<index_t, 1>> o = HostArrayOf(offsets);
  if (!o.ok()) {
    return o.status();
  }
  Result<Array<index_t, 1>> c = HostArrayOf(columns);
  if (!c.ok()) {
    return c.status();
  }
  Result<Array<double, 1>> v = HostArrayOf(values);
  if (!v.ok()) {
    return v.status();
  }
  return MakeCsr<double>(rows, rows, *o, *c, *v);
}

ArrayView<double, 1> HostView(double* data, index_t size) noexcept {
  const Extents<1> extents = *MakeExtents(size);
  const Layout<1> layout = *MakeLayout(extents, LayoutLeft{});
  return *MakeArrayView(View<double>(data, size, MemorySpace::kHost), layout);
}

void Multiply(const Csr& a, const double* x, double* y) noexcept {
  for (index_t i = 0; i < a.n; ++i) {
    double sum = 0.0;
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
      sum += a.values[k] * x[a.columns[k]];
    }
    y[i] = sum;
  }
}

Graph MakeGraph(const Csr& a) noexcept {
  std::vector<std::vector<index_t>> lists(static_cast<std::size_t>(a.n));
  for (index_t i = 0; i < a.n; ++i) {
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
      const index_t j = a.columns[k];
      if (j != i && a.values[k] != 0.0) {
        lists[static_cast<std::size_t>(i)].push_back(j);
        lists[static_cast<std::size_t>(j)].push_back(i);
      }
    }
  }
  Graph g;
  g.offsets.assign(static_cast<std::size_t>(a.n) + 1, 0);
  for (std::size_t i = 0; i < lists.size(); ++i) {
    std::vector<index_t>& l = lists[i];
    std::sort(l.begin(), l.end());
    l.erase(std::unique(l.begin(), l.end()), l.end());
    g.offsets[i + 1] = g.offsets[i] + static_cast<index_t>(l.size());
    g.neighbours.insert(g.neighbours.end(), l.begin(), l.end());
  }
  return g;
}

bool Connected(const Graph& graph, const std::vector<index_t>& members,
               std::vector<char>& mark) noexcept {
  if (members.empty()) {
    return true;
  }
  // mark: 1 = member not yet reached, 2 = reached.
  for (const index_t v : members) {
    mark[static_cast<std::size_t>(v)] = 1;
  }
  std::vector<index_t> stack{members.front()};
  mark[static_cast<std::size_t>(members.front())] = 2;
  std::size_t reached = 1;
  while (!stack.empty()) {
    const index_t v = stack.back();
    stack.pop_back();
    const auto first = static_cast<std::size_t>(v);
    for (index_t k = graph.offsets[first]; k < graph.offsets[first + 1]; ++k) {
      const auto w = static_cast<std::size_t>(
          graph.neighbours[static_cast<std::size_t>(k)]);
      if (mark[w] == 1) {
        mark[w] = 2;
        ++reached;
        stack.push_back(static_cast<index_t>(w));
      }
    }
  }
  for (const index_t v : members) {
    mark[static_cast<std::size_t>(v)] = 0;
  }
  return reached == members.size();
}

index_t DenseCholesky::Factor(index_t q, std::vector<double> a) noexcept {
  q_ = q;
  l_ = std::move(a);
  const auto n = static_cast<std::size_t>(q);
  const double scale = 4.0 * static_cast<double>(q) * kUnitRoundoff;
  for (std::size_t k = 0; k < n; ++k) {
    const double akk = l_[(k * n) + k];
    double d = akk;
    for (std::size_t j = 0; j < k; ++j) {
      d -= l_[(k * n) + j] * l_[(k * n) + j];
    }
    if (!(d > scale * akk) || !std::isfinite(d)) {
      return static_cast<index_t>(k);
    }
    const double r = std::sqrt(d);
    l_[(k * n) + k] = r;
    for (std::size_t i = k + 1; i < n; ++i) {
      double s = l_[(i * n) + k];
      for (std::size_t j = 0; j < k; ++j) {
        s -= l_[(i * n) + j] * l_[(k * n) + j];
      }
      l_[(i * n) + k] = s / r;
    }
  }
  return -1;
}

void DenseCholesky::Solve(double* x) const noexcept {
  const auto n = static_cast<std::size_t>(q_);
  for (std::size_t i = 0; i < n; ++i) {
    double s = x[i];
    for (std::size_t j = 0; j < i; ++j) {
      s -= l_[(i * n) + j] * x[j];
    }
    x[i] = s / l_[(i * n) + i];
  }
  for (std::size_t i = n; i-- > 0;) {
    double s = x[i];
    for (std::size_t j = i + 1; j < n; ++j) {
      s -= l_[(j * n) + i] * x[j];
    }
    x[i] = s / l_[(i * n) + i];
  }
}

Status LocalSolve(const SparseFactorization& f, std::vector<double>& b,
                  std::vector<double>& x) noexcept {
  const index_t m = f.rows();
  if (m == 0) {
    return Status::Ok();
  }
  return f.Solve(HostView(b.data(), m), HostView(x.data(), m));
}

Result<CsrMatrix<double>> Submatrix(const Csr& a,
                                    const std::vector<index_t>& keep,
                                    std::vector<index_t>& position) noexcept {
  for (std::size_t k = 0; k < keep.size(); ++k) {
    position[static_cast<std::size_t>(keep[k])] = static_cast<index_t>(k);
  }
  std::vector<index_t> offsets{0};
  std::vector<index_t> columns;
  std::vector<double> values;
  for (const index_t i : keep) {
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
      const index_t p = position[static_cast<std::size_t>(a.columns[k])];
      if (p >= 0) {
        columns.push_back(p);
        values.push_back(a.values[k]);
      }
    }
    offsets.push_back(static_cast<index_t>(columns.size()));
  }
  for (const index_t i : keep) {
    position[static_cast<std::size_t>(i)] = -1;
  }
  return MakeHostCsr(static_cast<index_t>(keep.size()), offsets, columns,
                     values);
}

}  // namespace imce::internal_decomposition_common
