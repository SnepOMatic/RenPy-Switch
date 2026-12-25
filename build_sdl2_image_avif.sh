#!/usr/bin/env bash
#
# build_sdl2_image_avif.sh — build a modern SDL2_image (2.8.x) with NATIVE AVIF support
# for the Switch Ren'Py loader.
#
# Why: devkitPro's switch-sdl2_image portlib is SDL2_image 2.0.4, which predates AVIF
# (added in SDL_image 2.6.0) — so AVIF can't just be "switched on" there. We build
# 2.8.x ourselves, decoding AVIF via libavif -> dav1d (both devkitPro packages).
#
# It installs into a PROJECT-LOCAL prefix, deps/sdl2_image/, so the system portlibs —
# and therefore other projects (engine-picker, Godot) — are left untouched.
# CMakeLists.txt uses it automatically when present and falls back to the stock 2.0.4
# (no AVIF) when it isn't.
#
#   One-time prereq (devkitPro package manager — the only step that needs sudo):
#       sudo dkp-pacman -S switch-libavif          # pulls in switch-dav1d
#
#   Then, as your NORMAL user (not sudo):
#       bash build_sdl2_image_avif.sh
#       ...and rebuild the loader as usual (build_engines.sh / build.bash).
#
set -euo pipefail

SDL_IMAGE_VER="${SDL_IMAGE_VER:-2.8.12}"
WEBP_VER="1.0.2"      # same version as the switch-libwebp portlib (identical headers/ABI)

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="$HERE/deps/sdl2_image"
WORK="$HERE/deps/.build"
JOBS="$(nproc 2>/dev/null || echo 4)"

if [ "$(id -u)" = "0" ]; then
    echo "ERROR: don't run this as root/sudo — it would leave root-owned files in deps/."
    exit 1
fi

export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
[ -f "$DEVKITPRO/switchvars.sh" ] || {
    echo "ERROR: $DEVKITPRO/switchvars.sh not found — is devkitPro (switch-dev) installed?"; exit 1; }
# shellcheck disable=SC1091
source "$DEVKITPRO/switchvars.sh"   # aarch64-none-elf CC/CFLAGS/LDFLAGS + PORTLIBS_PREFIX

NM="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-nm"

# ---------------------------------------------------------------------------
# 1. libavif + dav1d must be installed as devkitPro packages
# ---------------------------------------------------------------------------
missing=0
for lib in libavif.a libdav1d.a; do
    if [ ! -f "$PORTLIBS_PREFIX/lib/$lib" ]; then
        echo "MISSING: $PORTLIBS_PREFIX/lib/$lib"
        missing=1
    fi
done
if [ "$missing" = 1 ]; then
    echo
    echo "Install the AVIF decoder stack first (devkitPro package manager):"
    echo "    sudo dkp-pacman -S switch-libavif"
    exit 1
fi
echo "==> libavif + dav1d found in $PORTLIBS_PREFIX/lib"

mkdir -p "$PREFIX/lib/pkgconfig" "$PREFIX/include/SDL2" "$WORK"
# Our local prefix wins over portlibs for pkg-config lookups (e.g. a local libwebpdemux).
export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"

fetch() {   # fetch URL DEST — download once, reuse on re-runs
    [ -f "$2" ] || curl -fL --retry 3 -o "$2" "$1"
}

# ---------------------------------------------------------------------------
# 2. libwebpdemux — SDL2_image 2.8 requires BOTH libwebp and libwebpdemux for WebP.
#    If the portlib lacks demux, upgrading would silently DROP WebP support, so build
#    libwebp (same version as the portlib) with demux into the local prefix.
# ---------------------------------------------------------------------------
if [ -f "$PORTLIBS_PREFIX/lib/libwebpdemux.a" ]; then
    echo "==> libwebpdemux found in portlibs"
else
    echo "==> portlib has no libwebpdemux — building libwebp $WEBP_VER (+demux) locally"
    cd "$WORK"
    fetch "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-$WEBP_VER.tar.gz" \
          "libwebp-$WEBP_VER.tar.gz"
    rm -rf "libwebp-$WEBP_VER" && tar xf "libwebp-$WEBP_VER.tar.gz"
    cd "libwebp-$WEBP_VER"
    ./configure --prefix="$PREFIX" --host=aarch64-none-elf \
        --disable-shared --enable-static --enable-libwebpdemux \
        --disable-gl --disable-sdl --disable-png --disable-jpeg \
        --disable-tiff --disable-gif --disable-wic
    # Only the libraries (src/) — the example tools can't link for the Switch.
    make -C src -j"$JOBS"
    make -C src install
    [ -f "$PREFIX/lib/libwebpdemux.a" ] || { echo "ERROR: libwebpdemux.a wasn't produced"; exit 1; }
fi

# ---------------------------------------------------------------------------
# 3. SDL2_image 2.8.x with native AVIF
# ---------------------------------------------------------------------------
echo "==> building SDL2_image $SDL_IMAGE_VER"
cd "$WORK"
fetch "https://www.libsdl.org/projects/SDL_image/release/SDL2_image-$SDL_IMAGE_VER.tar.gz" \
      "SDL2_image-$SDL_IMAGE_VER.tar.gz"
rm -rf "SDL2_image-$SDL_IMAGE_VER" && tar xf "SDL2_image-$SDL_IMAGE_VER.tar.gz"
cd "SDL2_image-$SDL_IMAGE_VER"

# Same configure style as devkitPro's switch-sdl2_image PKGBUILD, plus:
#   * AVIF on and linked statically (there's no dlopen on the Switch)
#   * PNG/JPG through libpng/libjpeg, like the stock portlib (not the built-in stb)
#   * JXL/TIFF off — no libs for them; keeps the dependency set to what we link
./configure --prefix="$PREFIX" --host=aarch64-none-elf \
    --disable-shared --enable-static \
    --disable-sdltest --with-sdl-prefix="$PORTLIBS_PREFIX" \
    --disable-stb-image \
    --enable-avif --disable-avif-shared \
    --enable-png  --disable-png-shared \
    --enable-jpg  --disable-jpg-shared \
    --enable-webp --disable-webp-shared \
    --disable-jxl --disable-tif \
    --disable-tests

# configure only *warns* when it can't find a library, so check what it actually enabled.
echo "==> formats enabled by configure:"
fail=0
for fmt in AVIF WEBP PNG JPG; do
    if grep -q -- "-DLOAD_$fmt=1" Makefile; then
        echo "    $fmt: yes"
    else
        echo "    $fmt: NO"
        fail=1
    fi
done
if [ "$fail" = 1 ]; then
    echo "ERROR: a required format was not enabled — see the configure warnings above."
    exit 1
fi

# Build only the library: the showimage/showanim demos can't link for the Switch (this is
# what devkitPro's Makefile.in.patch works around for 2.0.4).
make -j"$JOBS" libSDL2_image.la

# Install by hand (avoids `make install` building the demos).
cp -f .libs/libSDL2_image.a "$PREFIX/lib/libSDL2_image.a"
if [ -f include/SDL_image.h ]; then
    cp -f include/SDL_image.h "$PREFIX/include/SDL2/SDL_image.h"
else
    cp -f SDL_image.h "$PREFIX/include/SDL2/SDL_image.h"
fi

# Prove AVIF really is compiled in (when it isn't, IMG_avif.c builds as a stub with no
# references into libavif).
if "$NM" "$PREFIX/lib/libSDL2_image.a" 2>/dev/null | grep -q " U avifDecoderCreate"; then
    echo "==> verified: libSDL2_image.a calls into libavif (native AVIF is compiled in)"
else
    echo "ERROR: libSDL2_image.a has no libavif references — AVIF was not compiled in."
    exit 1
fi

echo "SDL2_image $SDL_IMAGE_VER with native AVIF (libavif+dav1d), built $(date)" \
    > "$PREFIX/BUILD_INFO.txt"

# ---------------------------------------------------------------------------
# 4. Make the next loader build pick it up
# ---------------------------------------------------------------------------
cd "$HERE"
# Changing CMakeLists' mtime makes `make` re-run CMake, which detects deps/sdl2_image.
touch CMakeLists.txt
# Objects already compiled against the old 2.0.4 header won't rebuild on their own (that
# header didn't change), so touch every staged source that includes SDL_image.
if [ -d source ]; then
    if ! grep -rlE 'SDL_image\.h|sdl_image_compat\.h' source 2>/dev/null | xargs -r touch; then
        echo "WARN: couldn't touch files in source/ (ownership?). Do a clean rebuild of build/."
    fi
fi

echo
echo "==> Done. Local SDL2_image installed to: $PREFIX"
echo "    Now rebuild the loader as usual (build_engines.sh renpy, or build.bash)."
echo "    On boot, renpy_switch.log should show:  [img] SDL_image $SDL_IMAGE_VER: ... avif=1"
