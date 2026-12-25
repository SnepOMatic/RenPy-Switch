#!/usr/bin/env bash
# Builds renpy_loader.nro from a clean checkout, for GitHub Actions. Runs as root in the
# devkitpro/devkita64 container (.github/workflows/switch_release.yml). setup.bash is the
# same thing for a PC.
#   CI_DEPS_URL           the archive made by ci/make_ci_deps.sh
#   SDL3_REF              branch, tag or commit of SnepOMatic/SDL3-Switch
#   SWITCH_BUILD_NUMBER   release build number, shown in the .nro's version
# Output: raw/renpy_loader.nro
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
ROOT=$PWD
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export PATH="$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH"
PORTLIBS=$DEVKITPRO/portlibs/switch
export RENPY_VER=8.6.2
RENPY_TAG=8.6.2.26112614 # github.com/renpy/renpy; also written to vc_version.py below
SDL3_REF=${SDL3_REF:?}
SDL_IMAGE_REF=a7b0cba8bb5bb4a5c03f52594582d44e8f621ee5 # release-3.4.x
export ALLOW_ROOT=1

fetch_git() { # url ref dir
	git init -q "$3"
	git -C "$3" fetch -q --depth 1 "$1" "$2"
	git -C "$3" checkout -q FETCH_HEAD
	echo "$1 $2: $(git -C "$3" rev-parse HEAD)"
}

echo "::group::Host tools"
apt-get update
# The libGL/X11 libraries are for the desktop Ren'Py, which compiles the .rpy files.
apt-get install -y --no-install-recommends python3 python3-pip git curl unzip bzip2 xz-utils p7zip-full rsync \
	patch make cmake ninja-build pkg-config file ca-certificates libgl1 libegl1 libx11-6 libxext6
if ! command -v python3.13 >/dev/null; then
	python3 -m pip install --break-system-packages uv || python3 -m pip install uv
	export UV_PYTHON_INSTALL_DIR=/opt/uv-python
	uv python install 3.13
	ln -sf "$(uv python find --managed-python 3.13)" /usr/local/bin/python3.13
fi
python3.13 --version
python3.13 -m pip --version >/dev/null 2>&1 || python3.13 -m ensurepip
python3.13 -m pip install --break-system-packages "Cython>=3.3.0" setuptools wheel pkgconfig future six requests ecdsa
echo "::endgroup::"

echo "::group::devkitPro libraries"
dkp-pacman -Sy --noconfirm || true
for p in switch-pkg-config switch-mesa switch-libdrm_nouveau switch-zlib switch-bzip2 switch-ffmpeg \
	switch-libpng switch-libjpeg-turbo switch-libwebp switch-libavif switch-harfbuzz switch-freetype; do
	dkp-pacman -S --needed --noconfirm "$p" || echo "::warning::could not install $p"
done
curl -fL --retry 3 -o /tmp/switch-libfribidi-1.0.12-1-any.pkg.tar.xz \
	https://github.com/knautilus/Utils/releases/download/v1.0/switch-libfribidi-1.0.12-1-any.pkg.tar.xz
dkp-pacman -U --noconfirm /tmp/switch-libfribidi-1.0.12-1-any.pkg.tar.xz
echo "::endgroup::"

echo "::group::SDL3 (Switch fork)"
fetch_git https://github.com/SnepOMatic/SDL3-Switch.git "$SDL3_REF" /tmp/SDL3
cmake -S /tmp/SDL3 -B /tmp/SDL3-build -G Ninja -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" \
	-DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PORTLIBS" -DCMAKE_DISABLE_PRECOMPILE_HEADERS:BOOL=ON \
	-DSDL_STATIC=ON -DSDL_DUMMYVIDEO=OFF -DSDL_SHARED=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_ARMSVE2=OFF
cmake --build /tmp/SDL3-build
cmake --install /tmp/SDL3-build
echo "::endgroup::"

echo "::group::CPython for the Switch"
curl -fL --retry 3 -o /tmp/pynx-3.13.14-switch.tar.xz "$CI_DEPS_URL"
(cd /tmp && sha256sum -c "$ROOT/ci/pynx.sha256")
tar -xJf /tmp/pynx-3.13.14-switch.tar.xz -C ..
NXPY=../PyNX_python3.13.0_horizonOS_switch/python_build/nxpy3.13.14
mkdir -p "$PORTLIBS/include/python3.13"
cp "$NXPY/lib/libpython3.13.a" "$PORTLIBS/lib/"
cp -r "$NXPY/include/nxpy/." "$PORTLIBS/include/python3.13/"
echo "::endgroup::"

# SDL3 above is built without this, as on the PC (setup.bash changes it after SDL3).
grep -q 'LINKER_FLAGS_INIT "-fPIC' "$DEVKITPRO/cmake/Switch.cmake" ||
	sed -i 's/set(CMAKE_EXE_LINKER_FLAGS_INIT "/set(CMAKE_EXE_LINKER_FLAGS_INIT "-fPIC /' "$DEVKITPRO/cmake/Switch.cmake"

echo "::group::Ren'Py $RENPY_TAG and its SDK"
rm -rf renpy-source renpy_sdk
fetch_git https://github.com/renpy/renpy.git "refs/tags/$RENPY_TAG" renpy-source
cat > renpy-source/renpy/vc_version.py <<PY
branch = 'fix'
official = True
nightly = False
version = '$RENPY_TAG'
version_name = 'Real Artists Ship'
PY
H=renpy-source/src/libhydrogen/impl
tr -d '\r' < switch_enc.h > $H/random/switch_enc.h
tr -d '\r' < encryption.patch | patch -p1 -d $H
patch -p1 -d renpy-source < renpy.patch
mkdir -p renpy_sdk
curl -fL --retry 3 -o /tmp/sdk.tar.bz2 "https://www.renpy.org/dl/$RENPY_VER/renpy-$RENPY_VER-sdk.tar.bz2"
tar -xjf /tmp/sdk.tar.bz2 -C renpy_sdk
rm /tmp/sdk.tar.bz2
echo "::endgroup::"

fetch_git https://github.com/libsdl-org/SDL_image.git "$SDL_IMAGE_REF" /tmp/SDL_image
export SDL_IMAGE_SRC=/tmp/SDL_image

# Pure Python packages for lib.zip (repack_lib.sh would fetch them too).
mkdir -p switch_deps
python3.13 -m pip install --target switch_deps --no-compile ecdsa
rm -rf switch_deps/*.dist-info switch_deps/bin

mkdir -p raw/switch/romfs/Contents raw/switch/exefs
SKIP_GAME=1 bash build.bash
bash build_loader.sh

# build.bash goes on after some failures: check what matters.
C=raw/switch/romfs/Contents
[ -s $C/lib.zip ] && [ -s $C/renpy.py ] || { echo "::error::the romfs is incomplete"; exit 1; }
n=$(find $C/renpy/common -name '*.rpyc' | wc -l)
echo "$n compiled .rpyc files in renpy/common"
[ "$n" -ge 50 ] || { echo "::error::Ren'Py's own scripts weren't compiled (they can't be on the Switch)"; exit 1; }
ls -l raw/renpy_loader.nro
[ "$(stat -c %s raw/renpy_loader.nro)" -gt 30000000 ] || { echo "::error::renpy_loader.nro is too small"; exit 1; }
