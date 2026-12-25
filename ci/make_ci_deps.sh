#!/usr/bin/env bash
# Packs the CPython 3.13.14 build for the Switch (from the PyNX sibling repo) for GitHub
# Actions, which can't build it from scratch. Needed once, and again after rebuilding
# Python: raise CI_DEPS_TAG in .github/workflows/switch_release.yml each time.
#
#   bash ci/make_ci_deps.sh
#   gh release create ci-deps-1 --prerelease --title "Build dependencies for CI" \
#       --notes "Not for the Switch: CPython 3.13.14 for .github/workflows." ../ci-deps/pynx-3.13.14-switch.tar.xz
#
# (Or on github.com: Releases, Draft a new release, tag ci-deps-1, attach the file, tick
# "Set as a pre-release". It mustn't become the latest release: engine-picker looks there.)
# Commit ci/pynx.sha256 afterwards: the build checks the download against it.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
NAME=pynx-3.13.14-switch.tar.xz
P=PyNX_python3.13.0_horizonOS_switch
OUT="$PWD/../ci-deps"
mkdir -p "$OUT"
tar -C .. --sort=name --owner=0 --group=0 --numeric-owner --mode='u=rwX,go=rX' \
	--exclude='__pycache__' --exclude='Lib/test' --exclude='Lib/idlelib' --exclude='Lib/tkinter' \
	--exclude='Lib/turtledemo' --exclude='Lib/ensurepip' --exclude='Lib/site-packages' \
	-cf - "$P/LICENSE.md" "$P/icon.jpg" "$P/python_build/nxpy3.13.14/lib/libpython3.13.a" \
	"$P/python_build/nxpy3.13.14/include/nxpy" "$P/python_build/Python-3.13.14/Lib" "$P/python_build/Python-3.13.14/LICENSE" \
	| xz -T0 -6 > "$OUT/$NAME"
(cd "$OUT" && sha256sum "$NAME") > ci/pynx.sha256
ls -l "$OUT/$NAME"
cat ci/pynx.sha256
