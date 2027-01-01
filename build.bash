set -e

export DEVKITPRO=/opt/devkitpro
# Ren'Py version being built: must match renpy-source and the SDK in renpy_sdk/.
RENPY_VER="${RENPY_VER:-8.6.2}"

# Wipe the derived source/header trees before repopulating. A previous build that
# was interrupted (OOM, Ctrl-C, WSL shutdown) can leave correctly-SIZED but
# zero-filled files here — unflushed writes on the NTFS-backed drive. rsync's
# default size+mtime quick-check then sees a same-size file already present and
# SKIPS re-copying it, so the zeroed header (e.g. pyfreetype.h, renpygl.h) silently
# poisons every subsequent build (FT_ERRORS_H / GLuint undefined, etc.). Starting
# from empty guarantees the copies below are always real.
rm -rf source/module include/module include/gen
mkdir -p source/module include/module include/gen

# --- Cythonize Ren'Py via its setup.py -> renpy-source/tmp/gen/** ---
# `setup.py generate` (Ren'Py 8.6+) only runs Cython and writes src/Setup (the module
# list); it never compiles or touches host libraries, so no host SDL3 is needed.
echo "Cythonizing Ren'Py $RENPY_VER..."
pushd renpy-source
# CUBISM turns the Live2D module on; only sources/live2d/ is needed to compile it.
CUBISM="$PWD/../sources/live2d" python3.13 setup.py generate
popd

# --- Gather C sources into a flat source/module/ (CMake globs these) ---
# Cython modules: renamed for static linking (unique PyInit_*, full module names),
# plus include/gen/renpy_static_modules.h, the module list main.c registers.
python3.13 make_static_modules.py renpy-source source/module include/gen
cp renpy-source/src/*.c source/module/                # hand-written C (core, ffmedia, ftsupport, ...)
cp renpy-source/src/pygame/*.c source/module/         # alphablit, write_jpeg/png, rotozoom, gfxprimitives
cp renpy-source/src/tinyfiledialogs/*.c source/module/
cp renpy-source/src/libhydrogen/hydrogen.c source/module/
rm -f source/module/live2dcsm.c                       # sources/live2d/switch_live2d.c takes its place
rm -f source/module/tinyfiledialogs.c source/module/renpy.tfd.c    # native file dialogs (termios): not on Switch
rm -f source/module/hydrogen.c     # libhydrogen built via renpy.encryption (unity build) — avoid duplicate symbols

# --- Gather headers into a flat include/module/ ---
# (Cython's generated headers went to include/gen/ above, keeping their paths, since
#  the C sources include them as <renpy/pygame/surface_api.h>.)
rsync -am --include='*/' --include='*.h' --exclude='*' renpy-source/src/ include/module/
rsync -am --include='*/' --include='*.h' --exclude='*' renpy-source/renpy/ include/module/
find include/module -mindepth 2 -name '*.h' -exec mv -n -t include/module {} + 2>/dev/null || true
cp -r renpy-source/src/libhydrogen include/module/libhydrogen
find include/module -type d -empty -delete

cp sources/live2d/*.c source/module/   # Live2D: loads the library the user provides
cp sources/live2d/*.h include/module/
cp sources/main.c source/main.c
cp sources/video_player.c source/video_player.c
cp sources/video_player.h source/video_player.h
cp sources/game_picker.c source/game_picker.c
cp sources/game_picker.h source/game_picker.h
cp sources/switch_stubs.c source/module/switch_stubs.c   # ENOSYS stubs for libc funcs newlib lacks

echo "== source/module contents =="
ls source/module

# Local dependency builds the loader links (each a no-op once built): FreeType with
# WOFF2 (Ren'Py 8.6's fonts), SDL3_image and Assimp (3D models). Run before switchvars.sh, whose
# CC/CFLAGS would leak into their CMake configures.
[ -f deps/freetype/libs.cmake ] || bash build_freetype_switch.sh
[ -f deps/sdl3_image/lib/libSDL3_image.a ] || bash build_sdl3_image_switch.sh
[ -f deps/assimp/lib/libassimp.a ] || bash build_assimp_switch.sh

source /opt/devkitpro/switchvars.sh

rm -rf build
mkdir build
pushd build
cmake ..
# A full parallel build of the heavy C++/Cython units can exhaust RAM under high -j;
# the killed compiler leaves no .nso and no "error:" line. If the parallel build
# fails, retry serially (low memory) to finish the remaining objects + link.
make -j"$(nproc)" || { echo "== parallel make failed (likely OOM) — retrying serially =="; make; } || true
echo "===== PyInit symbols ====="
nm CMakeFiles/renpy-switch.dir/source/module/*.o | grep PyInit || true
echo "===== PyInit symbols ====="
popd

mkdir -p ./raw/switch/exefs

#mkdir -p ./raw/switch/exefs2
#cp -r /usr/local/lib/python3.9/dist-packages ./raw/switch/exefs2

mv ./build/renpy-switch.nso ./raw/switch/exefs/main

# --- Stage the Python tree + game, then compile .rpy -> .rpyc with the desktop SDK ---
# GAME_DIR: a Ren'Py project's game/ dir to embed (default: the bundled the_question demo).
GAME_DIR="${GAME_DIR:-renpy-source/the_question/game}"

# SKIP_GAME=1 -> build only the reusable engine (build/renpy-switch.elf + the romfs
# engine pieces renpy/, renpy.py, lib.zip) without embedding a playable game or
# producing the the_question.nro demo. Wrap real games afterwards with package_game.sh.
# NOTE: the demo game is still COMPILED internally below even when SKIP_GAME=1 —
# that same compile generates the renpy/common .rpyc that every package_game.sh output
# reuses, and the device romfs is read-only so common cannot be compiled there. Only
# the shipping of the game (into the romfs) and the demo NRO are skipped.
SKIP_GAME="${SKIP_GAME:-0}"

rm -rf renpy_clear
mkdir -p renpy_clear/game
cp ./renpy_sdk/*/renpy.sh ./renpy_clear/renpy.sh
cp -r ./renpy_sdk/*/lib ./renpy_clear/lib
cp -r ./renpy-source/renpy ./renpy_clear/renpy
cp ./renpy-source/renpy.py ./renpy_clear/renpy.py
cp -r "$GAME_DIR"/. ./renpy_clear/game/
rm -rf ./renpy_clear/lib/*mac*

pushd renpy_clear
./renpy.sh --compile . compile || true
find ./renpy/ -regex ".*\.\(pxd\|pyx\|rpym\|pxi\)" -delete
popd



# --- Assemble romfs/Contents (clean first so stale files don't linger) ---
rm -rf ./raw/switch/romfs/Contents/renpy ./raw/switch/romfs/Contents/game ./raw/switch/romfs/Contents/renpy.py
mkdir -p ./raw/switch/romfs/Contents/renpy
cp -r ./renpy_clear/renpy/common ./raw/switch/romfs/Contents/renpy/
# sdk-fonts (SourceHanSansLite CJK, Vazirmatn RTL) live outside renpy/common but are
# needed at runtime (e.g. the preferences screen). Fold them into common (on the
# font searchpath) so load_face() can find them.
cp ./renpy-source/sdk-fonts/*.ttf ./raw/switch/romfs/Contents/renpy/common/ 2>/dev/null || true
cp ./renpy_clear/renpy.py ./raw/switch/romfs/Contents/
if [ "$SKIP_GAME" = 1 ]; then
    echo "SKIP_GAME=1: not embedding a game into the romfs (engine-only build)."
else
    cp -r ./renpy_clear/game ./raw/switch/romfs/Contents/game
fi
# Optional boot splash shown by main.c during init — drop art at sources/splash.png.
[ -f sources/splash.png ] && cp sources/splash.png ./raw/switch/romfs/Contents/splash.png || true

# --- lib.zip = FULL CPython 3.13 stdlib + Ren'Py python package ---
# Built by repack_lib.sh, the same script the quick 'renpy' rebuild uses, so a full
# build and an incremental one ship the same lib.zip: the full stdlib, the patched
# renpy package, vendored ecdsa, and the Switch stand-ins (ssl without _ssl, an
# offline requests, socket.gethostname, lenient random.randrange).
bash repack_lib.sh

echo "== packaged homebrew layout (raw/switch) =="
find ./raw/switch -maxdepth 3 | sort

# --- Bundle a homebrew NRO (embeds romfs) for hbmenu / Ryujinx ---
if [ "$SKIP_GAME" = 1 ]; then
    # Loader NRO: engine + runtime, NO embedded game. It runs whatever archive is
    # named in sdmc:/renpy/game.txt (see the selection bridge in main.c), reading the
    # game's files on the fly. build/renpy-switch.elf + the romfs engine pieces are
    # reused; only game/ is absent.
    echo "SKIP_GAME=1: building loader NRO (no embedded game)."
    LOADER_TITLE="${TITLE:-RenPy Loader}"
    LOADER_AUTHOR="${AUTHOR:-RenpySwitch}"
    LOADER_ICON="${ICON:-../PyNX_python3.13.0_horizonOS_switch/icon.jpg}"
    $DEVKITPRO/tools/bin/nacptool --create "$LOADER_TITLE" "$LOADER_AUTHOR" "$RENPY_VER" ./raw/app.nacp
    LOADER_NRO_ICON=""; [ -f "$LOADER_ICON" ] && LOADER_NRO_ICON="--icon=$LOADER_ICON"
    $DEVKITPRO/tools/bin/elf2nro ./build/renpy-switch.elf ./raw/loader.nro \
        --nacp=./raw/app.nacp $LOADER_NRO_ICON --romfsdir=./raw/switch/romfs
    echo "== built ./raw/loader.nro =="
    ls -la ./raw/loader.nro
else
    TITLE="${TITLE:-The Question}"
    AUTHOR="${AUTHOR:-RenpySwitch}"
    ICON="${ICON:-../PyNX_python3.13.0_horizonOS_switch/icon.jpg}"
    $DEVKITPRO/tools/bin/nacptool --create "$TITLE" "$AUTHOR" "$RENPY_VER" ./raw/app.nacp
    NRO_ICON=""; [ -f "$ICON" ] && NRO_ICON="--icon=$ICON"
    $DEVKITPRO/tools/bin/elf2nro ./build/renpy-switch.elf ./raw/the_question.nro \
        --nacp=./raw/app.nacp $NRO_ICON --romfsdir=./raw/switch/romfs
    echo "== built ./raw/the_question.nro =="
    ls -la ./raw/the_question.nro
fi
