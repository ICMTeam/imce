#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Clone the reference repositories next to this one, at the pinned commits.
#
#   tools/fetch-refs.sh [directory]     default directory: ../imce-refs
#
# The references are read and copied from. They are never built against.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
dest="${1:-$root/../imce-refs}"
mkdir -p "$dest"

while read -r name url commit; do
  [[ -z "${name:-}" || "$name" == \#* ]] && continue
  dir="$dest/$name"
  if [[ ! -d "$dir/.git" ]]; then
    git init -q "$dir"
    git -C "$dir" remote add origin "$url"
  fi
  if ! git -C "$dir" cat-file -e "$commit^{commit}" 2>/dev/null; then
    git -C "$dir" fetch -q --depth 1 origin "$commit"
  fi
  git -C "$dir" -c advice.detachedHead=false checkout -q "$commit"
  echo "$name $(git -C "$dir" rev-parse HEAD)"
done < "$root/docs/references.lock"
