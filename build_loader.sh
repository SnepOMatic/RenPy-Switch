#!/usr/bin/env bash
# Packs the loader NRO from an existing engine build. Its version is "8.6.2-b101" for a
# release (SWITCH_BUILD_NUMBER, set by .github/workflows/switch_release.yml), else
# "8.6.2-dev"; engine-picker reads it to look for updates. Max. 15 characters.

rm -rf ./raw/switch/romfs/Contents/game
# Licence texts that must come with the compiled engine.
mkdir -p ./raw/switch/romfs/Contents/licenses
cp ./deps/assimp/LICENSE ./raw/switch/romfs/Contents/licenses/assimp.txt || exit 1
/opt/devkitpro/tools/bin/nacptool --create "RenPy Loader" "It's Rhew!" "${RENPY_VER:-8.6.2}-${SWITCH_BUILD_NUMBER:+b}${SWITCH_BUILD_NUMBER:-dev}" ./raw/app.nacp
/opt/devkitpro/tools/bin/elf2nro ./build/renpy-switch.elf ./raw/renpy_loader.nro \
    --nacp=./raw/app.nacp --icon=./logo.jpg \
    --romfsdir=./raw/switch/romfs
