#!/usr/bin/env bash
#
# build_assimp_switch.sh — Assimp for the Switch Ren'Py loader: 3D models (GLTFModel).
#
# Ren'Py's renpy.gl2.assimp loads glTF models (.gltf, .glb) through Assimp, which
# devkitPro doesn't have. This builds it (static, import only, just the glTF reader:
# the one format Ren'Py documents) into a PROJECT-LOCAL prefix, deps/assimp/, which
# CMakeLists.txt links; portlibs are left untouched.
#
# build.bash runs this automatically when deps/assimp is missing.
#
#   bash build_assimp_switch.sh          # download (once), build, install
#   CLEAN=1 bash build_assimp_switch.sh  # from a clean build directory
#
set -euo pipefail

ASSIMP_VER="${ASSIMP_VER:-6.0.6}"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="$HERE/deps/assimp"
WORK="$HERE/deps/.build/assimp"
SRC="$WORK/assimp-$ASSIMP_VER"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"

if [ "$(id -u)" = "0" ] && [ "${ALLOW_ROOT:-0}" != "1" ]; then   # CI containers run as root
    echo "ERROR: don't run this as root/sudo: it would leave root-owned files in deps/."
    exit 1
fi

export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
TOOLCHAIN="$DEVKITPRO/cmake/Switch.cmake"
[ -f "$TOOLCHAIN" ] || { echo "ERROR: $TOOLCHAIN not found: is devkitPro (switch-dev) installed?"; exit 1; }
[ -f "$DEVKITPRO/portlibs/switch/lib/libz.a" ] || { echo "MISSING: libz.a  (sudo dkp-pacman -S switch-zlib)"; exit 1; }

GEN_ARGS=()
if command -v ninja >/dev/null 2>&1; then
    GEN_ARGS=(-G Ninja)
fi

if [ "${CLEAN:-0}" = "1" ]; then
    rm -rf "$WORK/build"
fi
mkdir -p "$WORK" "$PREFIX"

TARBALL="$WORK/assimp-$ASSIMP_VER.tar.gz"
if [ ! -f "$TARBALL" ]; then
    curl -fL --retry 3 -o "$TARBALL.part" "https://github.com/assimp/assimp/archive/refs/tags/v$ASSIMP_VER.tar.gz"
    mv "$TARBALL.part" "$TARBALL"
fi
# Without its test models (most of the archive).
[ -f "$SRC/CMakeLists.txt" ] || tar -xzf "$TARBALL" -C "$WORK" --exclude='assimp-*/test'

cmake -S "$SRC" -B "$WORK/build" "${GEN_ARGS[@]}" \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DBUILD_SHARED_LIBS=OFF \
    -DASSIMP_NO_EXPORT=ON \
    -DASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT=OFF \
    -DASSIMP_BUILD_GLTF_IMPORTER=ON \
    -DASSIMP_BUILD_TESTS=OFF \
    -DASSIMP_BUILD_ASSIMP_TOOLS=OFF \
    -DASSIMP_BUILD_SAMPLES=OFF \
    -DASSIMP_BUILD_ZLIB=OFF \
    -DASSIMP_WARNINGS_AS_ERRORS=OFF \
    -DASSIMP_INSTALL=ON

cmake --build "$WORK/build" -j "$JOBS"
cmake --install "$WORK/build"

# The notices that must come with a compiled copy: Assimp's own, and those of the
# libraries inside it. build_loader.sh puts this file in the NRO.
{
    cat "$SRC/LICENSE"
    for l in pugixml/LICENSE.md rapidjson/license.txt utf8cpp/doc/LICENSE openddlparser/LICENSE earcut-hpp/LICENSE; do
        printf '\n\n==============================================================================\n%s (part of Assimp)\n==============================================================================\n\n' "${l%%/*}"
        cat "$SRC/contrib/$l"
    done
} > "$PREFIX/LICENSE"

echo
echo "==> Assimp $ASSIMP_VER installed in $PREFIX"
ls -l "$PREFIX/lib/"*.a
