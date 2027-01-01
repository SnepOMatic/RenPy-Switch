<div align="center">

# Ren'Py for Nintendo Switch

The [Ren'Py](https://www.renpy.org) 8.6.2 visual novel engine, running as Nintendo Switch homebrew.

[![Latest release](https://img.shields.io/github/v/release/SnepOMatic/RenPy-Switch?label=release)](https://github.com/SnepOMatic/RenPy-Switch/releases/latest)
[![Build](https://github.com/SnepOMatic/RenPy-Switch/actions/workflows/switch_release.yml/badge.svg)](https://github.com/SnepOMatic/RenPy-Switch/actions/workflows/switch_release.yml)

[Play a game](#play-a-game) · [What works](#what-works) · [Troubleshooting](#troubleshooting) · [Building](#building)

</div>

---

This is the engine only: one file, `renpy_loader.nro`, that runs Ren'Py games from the SD card as they are.
You normally start it from the [Switch Picker](https://github.com/SnepOMatic/Switch-Picker-for-Godot-and-RenPy), which lists
your games and installs and updates this engine for you.

## Play a game

1. Install the [Switch Picker](https://github.com/SnepOMatic/Switch-Picker-for-Godot-and-RenPy#install).
2. In the picker, press <kbd>+</kbd> and install **Ren'Py**.
3. Copy a game to `sdmc:/renpy/` on the SD card:
   - its Android build (`.apk`), or
   - its desktop build (`.zip`)
4. Choose it in the picker.

To install the engine by hand, copy `renpy_loader.nro` from the
[latest release](https://github.com/SnepOMatic/RenPy-Switch/releases/latest) to `sdmc:/switch/engines/`.

Like the picker, it needs the homebrew menu in full-memory mode: hold <kbd>R</kbd> while starting an installed game.

## What works

- **Ren'Py 8.6.2** on Python 3.13 and SDL3, with the GPU renderer (OpenGL ES).
- **Games as they are**, read straight from the `.apk` or `.zip`. Many games made with older Ren'Py versions run too.
- **Touch and controller** input, and the console's own keyboard for typing.
- **Video and sound**, through FFmpeg.
- **Images** in PNG, JPEG, WebP and AVIF, and WOFF2 fonts.
- **3D models:** `GLTFModel` loads glTF files (`.gltf`, `.glb`), through [Assimp](https://github.com/assimp/assimp).
- **Live2D**, once you've added Live2D's library yourself: see [Live2D](#live2d).

Saves are kept on the SD card in `sdmc:/renpy/saves/`, in one folder per game. New versions of a game keep using the same saves.

### What doesn't

- **Online features:** games that use the `requests` library load, but every request fails as if offline, and there is no TLS.
- Games that need their own compiled Python modules won't run.

## Live2D

Games that use Live2D need the **Cubism Core** library. It belongs to Live2D Inc. and isn't included here, so you have to
download it from them and accept their terms. Without it, such a game stops with a message that points to this page.

1. Open the [Cubism SDK for Native download page](https://www.live2d.com/en/sdk/download/native/). Read the license
   agreement there, and only go on if you agree to it and your use is allowed by it.
2. Download the SDK, **5-r.6 or newer** (Cubism 5.3 or later is required), and unpack the zip.
3. In the unpacked folder, find the **Android arm64-v8a** library:

   ```
   Core/dll/android/arm64-v8a/libLive2DCubismCore.so
   ```

   The files of the same name in the other folders (`x86_64`, `linux`, ...) don't work, and neither does the `.a` file.
4. Copy it to this place on the SD card. Create the folders if they don't exist:

   ```
   sdmc:/switch/renpy/live2d/libLive2DCubismCore.so
   ```

One copy is enough for all games. The library inside a game's own download isn't used: it's for another platform, or too old.
Please don't ask for the file here or share it with others: each user needs to get it from Live2D.

Live2D and Cubism are trademarks of Live2D Inc. This project isn't made, endorsed or supported by them.

## Troubleshooting

The engine writes a log to `sdmc:/renpy_switch.log`. If a game stops with an error,
[open an issue](https://github.com/SnepOMatic/RenPy-Switch/issues) with the game's name and that file.

## Building

GitHub Actions builds this from scratch in the `devkitpro/devkita64` container, and
[`ci/ci_build.sh`](ci/ci_build.sh) is the full recipe. For a PC with devkitPro (WSL or Linux):

```bash
sudo bash setup.bash                     # once: tools, libraries, the Ren'Py source and SDK
SKIP_GAME=1 bash build.bash              # the engine
bash build_loader.sh                     # raw/renpy_loader.nro
```

It needs these projects next to it:

| Project | Expected at | What for |
| --- | --- | --- |
| [PyNX](https://github.com/SnepOMatic/PyNX_python3_horizonOS_switch) | `../PyNX_python3.13.0_horizonOS_switch` | Python 3.13 for the Switch |
| [SDL3-Switch](https://github.com/SnepOMatic/SDL3-Switch) | `../../SDL3` | SDL3 for the Switch |
| [SDL_image](https://github.com/libsdl-org/SDL_image) (`release-3.4.x`) | `../../SDL_image` | Image loading |

The changes to Ren'Py itself are in [`renpy.patch`](renpy.patch), which is applied to the official source.

### Releasing

Push a tag that ends in `-switch`, such as `8.6.2.2-switch`. The workflow builds it, publishes a release, and the picker offers
it as an update. The build uses a prebuilt Python from the `ci-deps-1` pre-release: see
[`ci/make_ci_deps.sh`](ci/make_ci_deps.sh).

## Credits

- **[Ren'Py](https://www.renpy.org)** by Tom Rothamel and contributors
- **[greg6821-debug/RenpySwitch](https://github.com/greg6821-debug/RenpySwitch)**, which this port started from
- **[PyNX](https://github.com/layeraudioai/PyNX_python3.13.0_horizonOS_switch)**, for Python on the Switch
- **devkitPro / switchbrew**, for devkitA64, libnx and the libraries
- **[Assimp](https://github.com/assimp/assimp)** by the assimp team, for 3D models (BSD 3-Clause; its licence text is
  in `licenses/assimp.txt` inside the engine's NRO)

This is a personal, unofficial project. It isn't affiliated with Ren'Py or Nintendo, and comes without any warranty.
