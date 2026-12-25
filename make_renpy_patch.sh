#!/usr/bin/env bash
# make_renpy_patch.sh — regenerate renpy.patch as the diff between pristine
# Ren'Py source (RENPY_VER, default 8.6.2) and the hand-ported renpy-source tree
# (our Switch conditionals). setup.bash applies the result with `patch -p1` to its
# freshly downloaded source.
#
#     bash make_renpy_patch.sh
#     RENPY_VER=8.5.3 bash make_renpy_patch.sh     # for an older port
#
# src/libhydrogen is left out: setup.bash applies encryption.patch (and copies
# switch_enc.h) itself before renpy.patch, so including it here made the two clash.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PORTED="renpy-source"
RENPY_VER="${RENPY_VER:-8.6.2}"
TB="$HERE/renpy-$RENPY_VER-source.tar.bz2"
cd "$HERE"

[ -d "$PORTED" ] || { echo "ERROR: $PORTED not found next to this script"; exit 1; }

echo "==> extracting pristine $RENPY_VER source"
rm -rf .renpy-pristine && mkdir .renpy-pristine
if [ -f "$TB" ]; then
  tar -xf "$TB" -C .renpy-pristine --strip-components=1
else
  echo "   ($TB not present; downloading)"
  curl -L -o "/tmp/renpy-$RENPY_VER-source.tar.bz2" "https://www.renpy.org/dl/$RENPY_VER/renpy-$RENPY_VER-source.tar.bz2"
  tar -xf "/tmp/renpy-$RENPY_VER-source.tar.bz2" -C .renpy-pristine --strip-components=1
fi

echo "==> diffing pristine -> hand-ported"
# diff exits 1 when differences exist (expected), so guard against set -e.
diff -Naur \
  -x '__pycache__' -x '*.pyc' -x '*.pyo' -x '.git' -x '*.orig' -x '*.rej' \
  -x 'tmp' -x 'build' -x '*.so' -x 'libhydrogen' \
  -x 'Setup' -x 'Setup.tfd' -x 'stylesets.py' -x 'styleclass.pyx' -x 'style_*functions.pyx' \
  -x 'styleconstants.pxd' -x '*.rpyc' -x '*.rpymc' -x 'vc_version.py' \
  .renpy-pristine "$PORTED" > renpy.patch || true

rm -rf .renpy-pristine
echo "==> wrote renpy.patch  ($(grep -c '^+++ ' renpy.patch) files, $(wc -l < renpy.patch) lines)"
echo ""
echo "Files in the patch (expect ~10 .py files):"
grep '^+++ ' renpy.patch | sed 's#^+++ [^/]*/##; s/\t.*//'
