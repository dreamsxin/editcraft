#!/usr/bin/env bash
# Writes third_party/CUI-LOCAL-CHANGES.patch: how the vendored CUI copy in
# this project differs from a pristine CUI checkout.
#
#   tools/cui_local_changes.sh <path to a pristine CUI source tree>
#
# Line ending differences are ignored (a git checkout on Windows may have
# CRLF where the vendored copy has LF).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
upstream="${1:?usage: $0 <path to a pristine CUI source tree>}"
vendored="$root/third_party/cui"
out="$root/third_party/CUI-LOCAL-CHANGES.patch"

[ -f "$upstream/CMakeLists.txt" ] && [ -f "$upstream/include/cui/cui.h" ] || {
    echo "not a CUI source tree: $upstream" >&2
    exit 1
}

{
    echo "# Changes made to CUI inside EditCraft."
    echo "# Upstream commit: $(cat "$root/third_party/CUI_UPSTREAM_COMMIT")"
    echo "# Compared against: $upstream"
    echo "# Apply with: patch -p1 -d <cui source tree> < CUI-LOCAL-CHANGES.patch"
    diff -ruN --strip-trailing-cr --exclude=docs/images --exclude=web --exclude=.github \
        "$upstream" "$vendored" || true
} > "$out"

echo "wrote ${out#$root/}: $(grep -c '^diff ' "$out") file(s) changed"
