#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Write manifest.json for a sniffer release.

Usage: make_manifest.py <version> <out.json> <file.bin>...
File names must look like esphome-rid-sniffer-<chip>-v<version>.bin (board
"generic") or esphome-rid-sniffer-<chip>-<board>-v<version>.bin for
board-specific builds. <version> may be given as "0.1.2" or "v0.1.2"; the
file names always carry it with the "v" ("-v0.1.2.bin").
"""
import hashlib
import json
import os
import re
import sys


def main() -> int:
    if len(sys.argv) < 4:
        print(__doc__, file=sys.stderr)
        return 2
    version, out, files = sys.argv[1], sys.argv[2], sys.argv[3:]
    tag = "v" + version.lstrip("v")
    builds = []
    for path in sorted(files):
        name = os.path.basename(path)
        m = re.fullmatch(r"esphome-rid-sniffer-(esp32[a-z0-9]*)(?:-([a-z0-9]+))?-"
                         + re.escape(tag) + r"\.bin", name)
        if not m:
            print(f"unexpected file name: {name}", file=sys.stderr)
            return 1
        with open(path, "rb") as f:
            data = f.read()
        builds.append({
            "chip": m.group(1),
            "board": m.group(2) or "generic",
            "file": name,
            "offset": 0,
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        })
    manifest = {"name": "esphome-rid-sniffer", "version": version.lstrip("v"), "builds": builds}
    with open(out, "w") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
