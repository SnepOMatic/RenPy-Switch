#!/usr/bin/env python3
"""
switch_prep.py — normalise a Ren'Py game into a Switch-loader-friendly .zip.

The Switch loader reads games straight off the SD card out of a .zip/.apk, but a few
desktop/linux distribution habits make that slow or impossible on-device. This PC-side
tool fixes all of them up front, so the result "just works" and loads fast:

  1. Container:  .tar.bz2 / .tar.gz / .tar / .zip / .apk / an unpacked folder  ->  .zip
                 (a raw .tar.bz2 can't be read on-device — bz2 isn't built into the
                 Switch Python and a tarball is a solid stream with no random access).

  2. Nested .rpa:  stored UNCOMPRESSED in the output zip, so the loader maps a seekable
                   window straight into it — no slow one-time decompress to an SD cache.

  3. AVIF images:  decoded to a PNG sibling "<name>.avif.png" (SDL2_image on the Switch
                   has no AVIF support). The engine's AVIF shim serves the .png when the
                   game asks for the .avif. Needs one of avifdec / ImageMagick / ffmpeg
                   on PATH; without one, AVIF files are passed through with a warning.

Only the game/ subtree is kept by default (the loader uses its own bundled engine), so
the bundled renpy/ + launchers are dropped to save space. Use --keep-engine to retain.

Usage:
    python3 switch_prep.py INPUT [-o OUTPUT.zip] [--no-avif] [--keep-engine]
"""

import argparse
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

# Already-compressed payloads: store them (ZIP_STORED) so the loader reads them via a
# cheap seekable window with no in-RAM decompress. Everything else (scripts, text,
# fonts) is small and compresses well, so it's deflated to keep the output size down.
STORE_EXTS = {
    ".rpa", ".png", ".jpg", ".jpeg", ".gif", ".webp", ".avif",
    ".webm", ".mp4", ".mkv", ".avi", ".ogv",
    ".mp3", ".ogg", ".opus", ".oga", ".m4a", ".flac", ".wav",
    ".zip", ".rpyc",
}

AVIF_EXT = ".avif"


def log(msg):
    print(msg)
    sys.stdout.flush()


# --------------------------------------------------------------------------- #
# Staging: get the input into a plain directory we can work on.
# --------------------------------------------------------------------------- #

def stage_input(inp, work):
    """Extract/copy `inp` into directory `work`; return the staged root path."""
    dest = os.path.join(work, "src")
    os.makedirs(dest, exist_ok=True)

    low = inp.lower()
    if os.path.isdir(inp):
        log("[prep] input is a directory; copying...")
        shutil.copytree(inp, dest, dirs_exist_ok=True)
    elif low.endswith((".zip", ".apk")):
        log("[prep] extracting zip/apk...")
        with zipfile.ZipFile(inp) as z:
            z.extractall(dest)
    elif low.endswith((".tar.bz2", ".tbz2", ".tar.gz", ".tgz", ".tar")):
        log("[prep] extracting tarball...")
        # Stdlib tarfile picks the right (bz2/gz/none) decompressor from the mode "r:*".
        with tarfile.open(inp, "r:*") as t:
            t.extractall(dest)
    else:
        raise SystemExit("Unsupported input: %s (expected .zip/.apk/.tar.bz2/.tar.gz/.tar or a folder)" % inp)

    return dest


def find_game_dir(root):
    """
    Locate the Ren'Py 'game' directory anywhere under `root` — the one that actually
    holds the game (script_version.txt, a .rpa, or .rpyc files). Handles plain desktop
    layouts (<name>/game/) and mac bundles (<name>.app/Contents/Resources/autorun/game/).
    """
    best = None
    for dirpath, dirnames, filenames in os.walk(root):
        if os.path.basename(dirpath) != "game":
            continue
        has = ("script_version.txt" in filenames
               or any(f.endswith(".rpa") for f in filenames)
               or any(f.endswith(".rpyc") for f in filenames))
        if has:
            # Prefer the shallowest match.
            depth = dirpath.count(os.sep)
            if best is None or depth < best[0]:
                best = (depth, dirpath)
    return best[1] if best else None


# --------------------------------------------------------------------------- #
# AVIF -> PNG
# --------------------------------------------------------------------------- #

def _run(cmd):
    return subprocess.run(cmd, capture_output=True).returncode == 0


def pick_avif_converter(quality, lossless):
    """
    Return (func(src, dst)->bool, tool_name, out_ext). Prefers converting to WebP —
    it keeps alpha and compresses close to AVIF (PNG would bloat 10-20x), and the
    Switch's SDL2_image can decode WebP. Falls back to PNG only if no WebP-capable
    tool is on PATH. `dst` is always `<name>.avif` + out_ext.
    """
    # ImageMagick -> WebP (handles alpha; one step).
    for m in (["magick"], ["convert"]):
        if shutil.which(m[0]):
            if lossless:
                opt = ["-define", "webp:lossless=true"]
            else:
                opt = ["-quality", str(quality), "-define", "webp:lossless=false"]
            def conv(src, dst, _m=m, _opt=opt):
                return _run(_m + [src] + _opt + [dst])
            return conv, m[0] + "->webp", ".webp"

    # ffmpeg -> WebP (libwebp).
    if shutil.which("ffmpeg"):
        if lossless:
            opt = ["-lossless", "1"]
        else:
            opt = ["-quality", str(quality)]
        def conv(src, dst, _opt=opt):
            return _run(["ffmpeg", "-y", "-i", src, "-c:v", "libwebp"] + _opt + [dst])
        return conv, "ffmpeg->webp", ".webp"

    # avifdec (PNG/Y4M only) + cwebp -> WebP.
    if shutil.which("avifdec") and shutil.which("cwebp"):
        wopt = ["-lossless"] if lossless else ["-q", str(quality)]
        def conv(src, dst, _wopt=wopt):
            tmp = dst + ".tmp.png"
            try:
                if not _run(["avifdec", "--jobs", "all", src, tmp]):
                    return False
                return _run(["cwebp"] + _wopt + [tmp, "-o", dst])
            finally:
                try:
                    os.remove(tmp)
                except OSError:
                    pass
        return conv, "avifdec+cwebp->webp", ".webp"

    # Last resort: PNG (larger, but still decodable on-device). The engine shim checks
    # for .avif.webp first, then .avif.png, so either works.
    if shutil.which("avifdec"):
        def conv(src, dst):
            return _run(["avifdec", "--jobs", "all", src, dst])
        return conv, "avifdec->png (large; install cwebp/ffmpeg/ImageMagick for webp)", ".png"

    return None, None, None


def convert_avifs(game_dir, enabled, quality, lossless):
    """Decode every .avif under game_dir to a '<name>.avif.webp' (or .png) sibling.
    Returns (count, src_bytes, out_bytes) so we can report the size trade-off."""
    avifs = []
    for dp, _dn, fns in os.walk(game_dir):
        for fn in fns:
            if fn.lower().endswith(AVIF_EXT):
                avifs.append(os.path.join(dp, fn))

    if not avifs:
        return 0, 0, 0
    if not enabled:
        log("[prep] %d .avif found but --no-avif set; leaving as-is (will fail on-device)." % len(avifs))
        return 0, 0, 0

    conv, name, out_ext = pick_avif_converter(quality, lossless)
    if conv is None:
        log("[prep] WARNING: %d .avif found but no converter on PATH "
            "(install ImageMagick, ffmpeg, or avifdec+cwebp). Leaving as-is." % len(avifs))
        return 0, 0, 0

    mode = "lossless" if lossless else ("q%d" % quality)
    log("[prep] converting %d .avif -> %s (%s) with %s..." % (len(avifs), out_ext, mode, name))
    done = 0
    src_bytes = out_bytes = 0
    for src in avifs:
        dst = src + out_ext                     # keep the .avif; add <name>.avif.webp/.png
        if not os.path.exists(dst) and not conv(src, dst):
            log("[prep]   ! failed to convert %s" % os.path.relpath(src, game_dir))
            continue
        done += 1
        try:
            src_bytes += os.path.getsize(src)
            out_bytes += os.path.getsize(dst)
        except OSError:
            pass
    if src_bytes:
        log("[prep] converted %d/%d .avif  (%.1f MB avif -> %.1f MB %s, %.1fx)" % (
            done, len(avifs), src_bytes / 1e6, out_bytes / 1e6, out_ext.lstrip("."),
            (out_bytes / src_bytes) if src_bytes else 0))
    return done, src_bytes, out_bytes


# --------------------------------------------------------------------------- #
# Repack
# --------------------------------------------------------------------------- #

def write_zip(game_dir, out_zip, name):
    """Pack game_dir into out_zip as '<name>/game/...', choosing per-file compression."""
    stored = deflated = 0
    stored_bytes = 0
    with zipfile.ZipFile(out_zip, "w", allowZip64=True) as z:
        for dp, _dn, fns in os.walk(game_dir):
            for fn in sorted(fns):
                full = os.path.join(dp, fn)
                rel = os.path.relpath(full, game_dir).replace(os.sep, "/")
                arc = "%s/game/%s" % (name, rel)
                ext = os.path.splitext(fn)[1].lower()
                if ext in STORE_EXTS:
                    z.write(full, arc, compress_type=zipfile.ZIP_STORED)
                    stored += 1
                    stored_bytes += os.path.getsize(full)
                else:
                    z.write(full, arc, compress_type=zipfile.ZIP_DEFLATED)
                    deflated += 1
    return stored, deflated, stored_bytes


def main():
    ap = argparse.ArgumentParser(description="Prepare a Ren'Py game for the Switch loader.")
    ap.add_argument("input", help=".zip/.apk/.tar.bz2/.tar.gz/.tar or an unpacked game folder")
    ap.add_argument("-o", "--output", help="output .zip (default: <input-stem>-switch.zip)")
    ap.add_argument("--no-avif", action="store_true", help="don't convert .avif images")
    ap.add_argument("--webp-quality", type=int, default=90, metavar="0-100",
                    help="WebP quality for .avif conversion (default 90; lower = smaller)")
    ap.add_argument("--lossless", action="store_true",
                    help="convert .avif to LOSSLESS WebP (larger, pixel-exact)")
    ap.add_argument("--keep-engine", action="store_true",
                    help="(reserved) keep the bundled renpy/ — the loader uses its own, so normally dropped")
    args = ap.parse_args()

    inp = args.input
    if not os.path.exists(inp):
        raise SystemExit("No such input: " + inp)

    base = os.path.basename(inp.rstrip("/\\"))
    for suf in (".tar.bz2", ".tar.gz", ".tbz2", ".tgz", ".tar", ".zip", ".apk"):
        if base.lower().endswith(suf):
            base = base[: -len(suf)]
            break
    out_zip = args.output or (os.path.join(os.path.dirname(os.path.abspath(inp)), base + "-switch.zip"))

    work = tempfile.mkdtemp(prefix="switch_prep_")
    try:
        staged = stage_input(inp, work)
        game_dir = find_game_dir(staged)
        if not game_dir:
            raise SystemExit("Could not find a Ren'Py 'game/' directory inside the input.")
        log("[prep] game dir: %s" % os.path.relpath(game_dir, staged))

        n_avif, _av_src, _av_out = convert_avifs(
            game_dir, not args.no_avif, args.webp_quality, args.lossless)

        log("[prep] writing %s ..." % out_zip)
        stored, deflated, sbytes = write_zip(game_dir, out_zip, base)

        total = os.path.getsize(out_zip)
        log("[prep] done.")
        log("[prep]   output : %s (%.0f MB)" % (out_zip, total / 1e6))
        log("[prep]   stored : %d files (%.0f MB, read in place on-device)" % (stored, sbytes / 1e6))
        log("[prep]   deflated: %d files" % deflated)
        log("[prep]   avif conv: %d" % n_avif)
        log("[prep] Copy %s to sdmc:/renpy/ on your SD card." % os.path.basename(out_zip))
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
