#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Inside an independently authorised disposable worker only (ADR 0015 B).
# Run from the input repository. The outer supervisor records the command,
# worker identity and exit status. Never bootstrap this file on the GPU host.
set -euo pipefail

die() { echo "isolated.sh: $*" >&2; exit 2; }
usage() { die "usage: isolated.sh --commit FULL_SHA [--with APPROVED_DIR DEP_SHA] -- COMMAND [ARG...]"; }

[[ ${1:-} == --commit && ${2:-} =~ ^[0-9a-f]{40}$ ]] || usage
revision=$2
shift 2
dependency=
if [[ ${1:-} == --with ]]; then
  dependency=${2:-}
  pin=${3:-}
  [[ $dependency =~ ^/opt/imce/approved-deps/[a-zA-Z0-9][a-zA-Z0-9._-]*$ &&
     -d $dependency && $(realpath -e -- "$dependency") == "$dependency" ]] ||
    die "unapproved dependency directory"
  [[ $pin =~ ^[0-9a-f]{40}$ ]] || die "expected full dependency pin"
  shift 3
fi
[[ ${1:-} == -- && $# -ge 2 ]] || usage
shift
umask 077
scratch=$(mktemp -d /tmp/imce-source.XXXXXXXX)
trap 'rm -rf -- "$scratch"' EXIT

# cat-file reads blobs without checkout filters, attributes or hooks. The
# private destination starts empty and never contains a link or Git metadata.
read_git() {
  env -i PATH=/usr/bin:/bin HOME=/nonexistent GIT_CONFIG_NOSYSTEM=1 \
    GIT_NO_REPLACE_OBJECTS=1 GIT_TERMINAL_PROMPT=0 git -C "$@"
}
export_commit() {
  local repo=$1 commit=$2 dest=$3 entry meta path mode type oid
  [[ $(read_git "$repo" cat-file -t "$commit") == commit ]] || die "expected commit $commit"
  mkdir -- "$dest"
  read_git "$repo" ls-tree -rz --full-tree "$commit" > "$scratch/entries"
  while IFS= read -r -d '' entry; do
    meta=${entry%%$'\t'*}
    path=${entry#*$'\t'}
    read -r mode type oid <<< "$meta"
    [[ $type == blob && ( $mode == 100644 || $mode == 100755 ) ]] ||
      die "only regular blobs may be exported"
    case "/${path,,}/" in
      *'//'*|*'/./'*|*'/../'*|*'/.git/'*|*'/.env/'*|*'/.env.'*|*'/.ssh/'*|*'/.gnupg/'*|\
      *'/.aws/'*|*'/.netrc/'*|*'/.git-credentials/'*|*'/.claude/settings.local.json/'*|\
      *'/.kube/'*|*'/.codex/'*|*'/.imce/'*|*'/.config/gh/'*|*'/.docker/'*|*'/credentials/'*|*'/.npmrc/'*|*'.pem/'*|*'.key/'*)
        die "protected path in input tree" ;;
    esac
    mkdir -p -- "$(dirname -- "$dest/$path")"
    read_git "$repo" cat-file blob "$oid" > "$dest/$path"
    chmod "${mode#100}" -- "$dest/$path"
  done < "$scratch/entries"
}

export_commit . "$revision" "$scratch/work"
mounts=()
if [[ -n $dependency ]]; then
  [[ $(read_git "$dependency" rev-parse --absolute-git-dir) == "$dependency" &&
     $(read_git "$dependency" rev-parse --is-bare-repository) == true &&
     $(read_git "$dependency" rev-parse --verify HEAD) == "$pin" ]] ||
    die "dependency pin must match the approved bare repository"
  export_commit "$dependency" "$pin" "$scratch/dep"
  mounts=(--ro-bind "$scratch/dep" /with)
  echo "isolated.sh: dependency $dependency $pin" >&2
fi
if [[ -d /usr/lib/wsl ]]; then
  mounts+=(--tmpfs /usr/lib/wsl --remount-ro /usr/lib/wsl)
fi
echo "isolated.sh: source commit $revision" >&2
# /usr is the disposable worker's pre-inspected toolchain image. No host
# /etc, Git objects, credential store, user environment or input fd is shared.
env -i PATH=/usr/bin:/bin bwrap --unshare-all --new-session --die-with-parent \
  --ro-bind /usr /usr \
  --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib64 /lib64 \
  --dir /etc --dir /empty-home --proc /proc --dev /dev --tmpfs /tmp \
  --bind "$scratch/work" /work "${mounts[@]}" --chdir /work --remount-ro / \
  --clearenv --setenv HOME /empty-home --setenv TMPDIR /tmp --setenv LANG C.UTF-8 \
  --setenv PATH /usr/local/cuda/bin:/usr/local/bin:/usr/bin:/bin \
  -- "$@" </dev/null
