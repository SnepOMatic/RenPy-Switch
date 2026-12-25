#!/usr/bin/env bash
#
# build_freetype_switch.sh — FreeType with WOFF2 support, for the Switch Ren'Py loader.
#
# Ren'Py 8.6 ships its built-in fonts as WOFF2 (renpy/common/DejaVuSans.woff2, ...),
# and games built with it carry those too. FreeType only reads WOFF2 when built with
# Brotli, and devkitPro's switch-freetype isn't, so every text draw died with
# "FreetypeError: 2: unknown file format". This builds Brotli and FreeType (static,
# Brotli + zlib + libpng) into a PROJECT-LOCAL prefix, deps/freetype/, which
# CMakeLists.txt links in place of the portlib; portlibs are left untouched.
#
# build.bash runs this automatically when deps/freetype is missing.
#
#   bash build_freetype_switch.sh          # download (once), build, install
#   CLEAN=1 bash build_freetype_switch.sh  # from clean build directories
#
set -euo pipefail

BROTLI_VER="${BROTLI_VER:-1.1.0}"
FT_VER="${FT_VER:-2.13.3}"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="$HERE/deps/freetype"
WORK="$HERE/deps/.build/freetype"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"

if [ "$(id -u)" = "0" ] && [ "${ALLOW_ROOT:-0}" != "1" ]; then   # CI containers run as root
    echo "ERROR: don't run this as root/sudo: it would leave root-owned files in deps/."
    exit 1
fi

export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
TOOLCHAIN="$DEVKITPRO/cmake/Switch.cmake"
PORTLIBS="$DEVKITPRO/portlibs/switch"
[ -f "$TOOLCHAIN" ] || { echo "ERROR: $TOOLCHAIN not found: is devkitPro (switch-dev) installed?"; exit 1; }
for lib in libpng.a libz.a; do
    [ -f "$PORTLIBS/lib/$lib" ] || { echo "MISSING: $PORTLIBS/lib/$lib  (sudo dkp-pacman -S switch-libpng switch-zlib)"; exit 1; }
done

GEN_ARGS=()
if command -v ninja >/dev/null 2>&1; then
    GEN_ARGS=(-G Ninja)
fi

if [ "${CLEAN:-0}" = "1" ]; then
    rm -rf "$WORK/brotli-build" "$WORK/freetype-build"
fi
mkdir -p "$WORK" "$PREFIX"

fetch() {   # fetch URL DEST: download once, reuse on re-runs
    [ -f "$2" ] || curl -fL --retry 3 -o "$2" "$1"
}

# --- Brotli (decoder for WOFF2) ---------------------------------------------
fetch "https://github.com/google/brotli/archive/refs/tags/v$BROTLI_VER.tar.gz" "$WORK/brotli-$BROTLI_VER.tar.gz"
rm -rf "$WORK/brotli-$BROTLI_VER" && tar -xzf "$WORK/brotli-$BROTLI_VER.tar.gz" -C "$WORK"

cmake -S "$WORK/brotli-$BROTLI_VER" -B "$WORK/brotli-build" "${GEN_ARGS[@]}" \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DBUILD_SHARED_LIBS=OFF \
    -DBROTLI_DISABLE_TESTS=ON
# Only the decoder libraries: Brotli's command-line tool doesn't link for the Switch
# (no chown/utimensat), and its install step would want it. Copy libs + headers.
cmake --build "$WORK/brotli-build" -j "$JOBS" --target brotlicommon brotlidec
mkdir -p "$PREFIX/lib" "$PREFIX/include/brotli"
find "$WORK/brotli-build" -maxdepth 1 -name 'libbrotli*.a' -exec cp {} "$PREFIX/lib/" \;
cp "$WORK/brotli-$BROTLI_VER/c/include/brotli/"*.h "$PREFIX/include/brotli/"

# Brotli 1.0.x names its static libraries *-static.a; 1.1.x doesn't.
brotli_lib() {
    if [ -f "$PREFIX/lib/lib$1.a" ]; then echo "$PREFIX/lib/lib$1.a";
    elif [ -f "$PREFIX/lib/lib$1-static.a" ]; then echo "$PREFIX/lib/lib$1-static.a";
    else echo "ERROR: lib$1.a not built" >&2; exit 1; fi
}
BROTLIDEC="$(brotli_lib brotlidec)"
BROTLICOMMON="$(brotli_lib brotlicommon)"

# --- FreeType ----------------------------------------------------------------
fetch "https://downloads.sourceforge.net/project/freetype/freetype2/$FT_VER/freetype-$FT_VER.tar.xz" "$WORK/freetype-$FT_VER.tar.xz"
rm -rf "$WORK/freetype-$FT_VER" && tar -xJf "$WORK/freetype-$FT_VER.tar.xz" -C "$WORK"

# Brotli is named explicitly: the Switch toolchain only searches portlibs, and our
# prefix is outside it. HarfBuzz is off here (FreeType only uses it for autohinting
# of complex scripts, and the portlib harfbuzz itself links FreeType: a cycle).
cmake -S "$WORK/freetype-$FT_VER" -B "$WORK/freetype-build" "${GEN_ARGS[@]}" \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DBUILD_SHARED_LIBS=OFF \
    -DFT_REQUIRE_BROTLI=ON \
    -DBROTLIDEC_INCLUDE_DIRS="$PREFIX/include" \
    -DBROTLIDEC_LIBRARIES="$BROTLIDEC;$BROTLICOMMON" \
    -DFT_REQUIRE_ZLIB=ON \
    -DFT_REQUIRE_PNG=ON \
    -DFT_DISABLE_BZIP2=ON \
    -DFT_DISABLE_HARFBUZZ=ON
cmake --build "$WORK/freetype-build" -j "$JOBS"
cmake --install "$WORK/freetype-build"

# Prove WOFF2 support is compiled in: the WOFF2 reader calls Brotli's decoder.
NM="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-nm"
# (nm's output is captured first: `nm | grep -q` fails under pipefail when grep's early
#  exit leaves nm with a broken pipe.)
FT_SYMS="$("$NM" "$PREFIX/lib/libfreetype.a" 2>/dev/null || true)"
if grep -q " U BrotliDecoderDecompress" <<<"$FT_SYMS"; then
    echo "==> verified: libfreetype.a has WOFF2 (calls BrotliDecoderDecompress)"
else
    echo "ERROR: libfreetype.a has no Brotli references: WOFF2 was not compiled in."
    exit 1
fi

# The link line CMakeLists.txt uses, in dependency order.
cat > "$PREFIX/libs.cmake" <<CMAKE
# Generated by build_freetype_switch.sh: FreeType $FT_VER + Brotli $BROTLI_VER, link order.
set(SWITCH_FREETYPE_LIBS
    "$PREFIX/lib/libfreetype.a"
    "$PORTLIBS/lib/libpng.a"
    "$PORTLIBS/lib/libz.a"
    "$BROTLIDEC"
    "$BROTLICOMMON")
CMAKE

echo
echo "==> FreeType $FT_VER (with WOFF2) installed in $PREFIX"
ls -l "$PREFIX/lib/"*.a
