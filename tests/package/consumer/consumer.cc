// SPDX-License-Identifier: Apache-2.0
// Consumer of an IMCE installation or source tree (CTX-F-PACKAGE A1): it
// includes the four umbrella headers, links IMCE::engine and calls a
// function of every layer and the JSON reader of foundation.io, which is
// built on the header-only nlohmann_json linked by IMCE::foundation.
#include <cstdio>
#include <string>

#include "imce/engine.h"
#include "imce/foundation.h"
#include "imce/kernels.h"
#include "imce/solvers.h"

int main() {
  // The layer indices of docs/OS.md binding rule 6.
  if (imce::FoundationLayerIndex() != 0 || imce::KernelsLayerIndex() != 1 ||
      imce::SolversLayerIndex() != 2 || imce::EngineLayerIndex() != 3) {
    std::puts("imce consumer: wrong layer index");
    return 1;
  }
  // ParseJson reads with nlohmann_json; WriteJson writes the members in key
  // order and 0.5, exact in binary, as its shortest text.
  const imce::Result<imce::Json> value = imce::ParseJson("{\"b\":1,\"a\":0.5}");
  if (!value.ok()) {
    std::puts("imce consumer: ParseJson failed");
    return 1;
  }
  const imce::Result<std::string> text = imce::WriteJson(*value);
  if (!text.ok() || *text != "{\"a\":0.5,\"b\":1}") {
    std::puts("imce consumer: WriteJson did not give {\"a\":0.5,\"b\":1}");
    return 1;
  }
  std::puts("imce consumer: ok");
  return 0;
}
