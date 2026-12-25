#!/usr/bin/env python3
"""Writes version.json for a release: what engine-picker's updater reads.

    release_manifest.py --out dist/version.json godot4=dist/godot4_loader.nro@<commit> ...

Version and build number come from the .nro itself (its NACP display version,
"4.7.3-b101"), which is also what the picker compares on the Switch.
"""
import argparse
import hashlib
import json
import os
import re
import struct
import sys


def nacp_version(data, name):
    if data[0x10:0x14] != b"NRO0":
        sys.exit(name + ": not an .nro")
    assets = struct.unpack_from("<I", data, 0x18)[0]
    if data[assets : assets + 4] != b"ASET":
        sys.exit(name + ": no icon/NACP/romfs in this .nro")
    nacp = struct.unpack_from("<Q", data, assets + 0x18)[0]
    return data[assets + nacp + 0x3060 : assets + nacp + 0x3070].split(b"\0")[0].decode()


ap = argparse.ArgumentParser()
ap.add_argument("--out", required=True)
ap.add_argument("files", nargs="+", metavar="id=path@commit")
args = ap.parse_args()

files = []
for spec in args.files:
    m = re.fullmatch(r"(\w+)=(.+)@([0-9a-f]*)", spec)
    if not m:
        sys.exit("bad argument: " + spec)
    ident, path, commit = m.groups()
    with open(path, "rb") as f:
        data = f.read()
    version = nacp_version(data, path)
    build = re.search(r"-b(\d+)$", version)
    if not build:
        sys.exit("%s: version %r has no build number (SWITCH_BUILD_NUMBER not set?)" % (path, version))
    files.append(
        {
            "id": ident,
            "file": os.path.basename(path),
            "version": version,
            "build": int(build.group(1)),
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
            "commit": commit,
        }
    )

with open(args.out, "w") as f:
    json.dump({"build": max(x["build"] for x in files), "files": files}, f, indent=1)
    f.write("\n")
print(open(args.out).read())
