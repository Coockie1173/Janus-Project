#!/usr/bin/env python3
"""The shaders/ folder a release ships, from one or more shadercache/ folders.

    tools/collect_shaders.py OUT CACHE [CACHE ...]

A shadercache/ holds three things. Only the first two come along:
  src_<hash>.glsl   a program's code ("wiikit-program <vertex flags> <vs bytes> <fs bytes>", then both),
                    named by a hash of the text alone, so the same from any GPU or driver
  variants.txt      "<program hash> <state>" or "uber <state>": the states draws asked for each in
  <hash>.bin        the driver's compiled program: this GPU and driver only, left out

So the caches of other people's runs (an AMD player's, a tester's who played other levels) merge
into the same folder. OUT's own files are kept: running it again only adds.
"""
import os
import re
import shutil
import sys

SRC = re.compile(r"^src_[0-9a-f]{16}\.glsl$")
VARIANT = re.compile(r"^([0-9a-f]{16}|uber) ([0-9A-Fa-f]{1,8})$")


def valid_source(path):
    # the header and both texts there, as the renderer reads it (a cut-off file is skipped)
    with open(path, "rb") as f:
        data = f.read()
    head, _, rest = data.partition(b"\n")
    parts = head.split()
    if len(parts) != 4 or parts[0] != b"wiikit-program":
        return False
    try:
        return len(rest) == int(parts[2]) + int(parts[3])
    except ValueError:
        return False


def main(argv):
    if len(argv) < 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    out, caches = argv[1], argv[2:]
    os.makedirs(out, exist_ok=True)

    programs = {}                                              # hash -> the file it comes from
    for d in [out] + caches:
        if not os.path.isdir(d):
            print(f"{d}: not a folder, skipped", file=sys.stderr)
            continue
        for name in sorted(os.listdir(d)):
            if SRC.match(name) and name[4:20] not in programs and valid_source(os.path.join(d, name)):
                programs[name[4:20]] = os.path.join(d, name)

    variants, unknown = set(), 0
    for d in [out] + caches:
        try:
            lines = open(os.path.join(d, "variants.txt"), encoding="ascii", errors="replace").read().split("\n")
        except OSError:
            continue
        for line in lines:
            m = VARIANT.match(line.strip())
            if not m:
                continue
            if m[1] != "uber" and m[1] not in programs:        # its program's code isn't anywhere
                unknown += 1
                continue
            variants.add(f"{m[1]} {int(m[2], 16):08X}")

    added = 0
    for h, path in programs.items():
        dest = os.path.join(out, f"src_{h}.glsl")
        if not os.path.exists(dest):
            shutil.copyfile(path, dest)
            added += 1
    with open(os.path.join(out, "variants.txt"), "w", newline="\n") as f:
        for v in sorted(variants):
            f.write(v + "\n")

    print(f"{out}: {len(programs)} programs ({added} new), {len(variants)} states"
          + (f", {unknown} states of programs not given left out" if unknown else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
