set -e

export DEVKITPRO=/opt/devkitpro
export RENPY_VER=8.6.2

apt-get -y update
apt-get -y upgrade

apt -y install build-essential checkinstall
apt -y install libncursesw5-dev libssl-dev libsqlite3-dev tk-dev libgdbm-dev libc6-dev libbz2-dev

apt -y install python3.13 python3.13-dev python3.13-venv python3-pip curl wget unzip p7zip-full
# Установка pip для Python 3.9
curl -sS https://bootstrap.pypa.io/get-pip.py | python3.13 || true  # python3.13 already has a working pip; non-fatal
python3.13 -m pip --version || true


# Установка Cython 0.29.x (обязательно, а не 3.0+)
python3.13 -m pip install --upgrade pip || true  # debian's pip can't self-uninstall; non-fatal
python3.13 -m pip install "Cython>=3.3.0"  # Ren'Py 8.6's pyproject.toml requires >= 3.3
python3.13 -m pip install future six requests ecdsa pefile setuptools wheel
python3.13 -m pip install pycryptodomex numpy


# Системные зависимости для компиляции хост-инструментов.
# (Ren'Py 8.6 is only Cython-*generated* on the host (`setup.py generate`), which needs
#  no host SDL; these stay for the desktop tools.)
apt-get -y install libsdl2-dev libsdl2-image-dev libjpeg-dev \
    libpng-dev libsdl2-ttf-dev libsdl2-mixer-dev libavformat-dev \
    libswscale-dev libglew-dev libfribidi-dev libharfbuzz-dev \
    libavcodec-dev libswresample-dev libsdl2-gfx-dev libgl1 \
    libwebp-dev libopenal-dev libvorbis-dev libopusfile-dev \
    libmpg123-dev libmodplug-dev libflac-dev libvpx-dev\
    pkg-config autoconf automake libtool

python3 --version


curl -LOC - https://github.com/knautilus/Utils/releases/download/v1.0/switch-libfribidi-1.0.12-1-any.pkg.tar.xz
dkp-pacman -U --noconfirm switch-libfribidi-1.0.12-1-any.pkg.tar.xz

# Install the locally-built CPython 3.13.14 (from the PyNX sibling repo) into portlibs.
# Override NXPY if the PyNX build output lives elsewhere.
export NXPY=${NXPY:-$(pwd)/../PyNX_python3.13.0_horizonOS_switch/python_build/nxpy3.13.14}
mkdir -p $DEVKITPRO/portlibs/switch/include/python3.13
cp "$NXPY/lib/libpython3.13.a" $DEVKITPRO/portlibs/switch/lib/
cp -r "$NXPY/include/nxpy/." $DEVKITPRO/portlibs/switch/include/python3.13/


# FFmpeg: use devkitPro's prebuilt switch-ffmpeg instead of building 6.0 from
# source — devkitA64's GCC 16 ICEs (segfaults) compiling FFmpeg 6.0 (vp9recon.c
# etc.). pacman installs matched libav* + codec deps into portlibs/switch.
source $DEVKITPRO/switchvars.sh
dkp-pacman -S --needed --noconfirm switch-ffmpeg

# Ren'Py 8.6 runs on SDL3. devkitPro ships neither SDL3 nor SDL3_image, so:
#   * SDL3: the Switch fork in ../../SDL3 (its build-switch.sh installs into portlibs);
#   * SDL3_image: built from ../../SDL_image (release-3.4.x) into deps/sdl3_image by
#     build_sdl3_image_switch.sh, which needs these image libraries from portlibs.
# harfbuzz is linked directly (Ren'Py's hbfont/ftfont); SDL2_ttf used to pull it in.
dkp-pacman -S --needed --noconfirm switch-libpng switch-libwebp switch-libavif switch-harfbuzz switch-freetype
if [ -f ../../SDL3/build-switch.sh ]; then
    ( cd ../../SDL3 && bash build-switch.sh )
else
    echo "NOTE: ../../SDL3 (the SDL3 Switch fork) not found; install SDL3 into portlibs before build.bash."
fi

export LD_LIBRARY_PATH=$DEVKITPRO/portlibs/switch/lib:$LD_LIBRARY_PATH
export PYTHONPATH=$DEVKITPRO/portlibs/switch/lib/python3.13:$PYTHONPATH
export C_INCLUDE_PATH=$DEVKITPRO/portlibs/switch/include:$C_INCLUDE_PATH
export CPLUS_INCLUDE_PATH=$DEVKITPRO/portlibs/switch/include:$CPLUS_INCLUDE_PATH


rm switch-libfribidi-1.0.12-1-any.pkg.tar.xz

/bin/bash -c 'sed -i'"'"'.bak'"'"' '"'"'s/set(CMAKE_EXE_LINKER_FLAGS_INIT "/set(CMAKE_EXE_LINKER_FLAGS_INIT "-fPIC /'"'"' $DEVKITPRO/cmake/Switch.cmake'


# pygame_sdl2 is merged into renpy.pygame as of Ren'Py 8.5 — no separate download.
# The SDK compiles the .rpyc files at build time, so its version must match RENPY_VER.
curl -LOC - https://www.renpy.org/dl/$RENPY_VER/renpy-$RENPY_VER-sdk.zip
curl -LOC - https://www.renpy.org/dl/$RENPY_VER/renpy-$RENPY_VER-source.tar.bz2
#curl -LOC - https://dl.otorh.in/github/rawproject.zip

rm -rf renpy-$RENPY_VER-source renpy-source
tar -xf renpy-$RENPY_VER-source.tar.bz2
mv renpy-$RENPY_VER-source renpy-source
rm renpy-$RENPY_VER-source.tar.bz2

rm -rf renpy-$RENPY_VER-sdk renpy_sdk
unzip -qq renpy-$RENPY_VER-sdk.zip -d renpy_sdk
rm renpy-$RENPY_VER-sdk.zip


cp -rf switch_enc.h renpy-source/src/libhydrogen/impl/random
cp -rf encryption.patch renpy-source/src/libhydrogen/impl

#rm -rf raw
#unzip -qq rawproject.zip -d raw
#rm rawproject.zip

pushd renpy-source/src/libhydrogen/impl
# Idempotent: re-running setup.bash on an already-patched tree must NOT re-apply
# (GNU patch would detect a reversed patch and REVERT the __SWITCH__ branch,
# breaking libhydrogen's RNG backend -> "#error Unsupported platform"). Skip if
# the branch is already present; otherwise apply, discarding any reject files.
if grep -q '__SWITCH__' random.h; then
    echo "encryption.patch already applied (random.h has __SWITCH__) — skipping"
else
    patch -p1 --forward -r - < encryption.patch
fi
popd

pushd renpy-source
# renpy.patch is regenerated from the hand-ported tree (run make_renpy_patch.sh).
patch -p1 < ../renpy.patch
rm -rf tmp/gen tmp/gen3 tmp/gen3-static
popd

# SDL3_image for the loader (needs the SDL3 install above). Run as the normal user:
# the script refuses root so deps/ doesn't end up root-owned.
if [ "$(id -u)" = "0" ] && [ -n "${SUDO_USER:-}" ]; then
    sudo -u "$SUDO_USER" env DEVKITPRO=$DEVKITPRO bash build_sdl3_image_switch.sh
    sudo -u "$SUDO_USER" env DEVKITPRO=$DEVKITPRO bash build_freetype_switch.sh
else
    bash build_sdl3_image_switch.sh
    bash build_freetype_switch.sh   # FreeType with WOFF2: Ren'Py 8.6's fonts
fi
