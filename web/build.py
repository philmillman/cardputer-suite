"""Builds the web flasher into web/dist: the page, the three firmwares, a manifest, the
manuals under manual/, the SD card page under sd/ with the repo's midi/ beside it, the
simulator under sim/ (host/sim/README.md), and the preset editor under presets/ with the
synth built for it.

Run from anywhere:

    python3 -I web/build.py                # builds app, cards and sistra, and the manuals, first
    python3 -I web/build.py --skip-build   # packages what's already in firmware/.pio/build
    python3 -I web/build.py --skip-manual  # packages what's already in host/out/manual/site
    python3 -I web/build.py --skip-sim     # packages what's already in host/out/sim-web
    python3 -I web/build.py --skip-synth   # packages what's already in host/out/synth-web

The images go where `pio run -t upload` puts them (firmware/partitions.csv and
firmware/upload_slot.py): the bootloader, the partition table and otadata, then Bay Mud in
factory and Workshop Cardputer in ota_0. Sistra Cardputer has its own set, from its own
table (firmware/partitions_sistra.csv): it goes on a board by itself. The page picks which
to write.
"""

import argparse
import binascii
import datetime
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys

WEB = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(WEB)
FIRMWARE = os.path.join(ROOT, "firmware")
BUILD = os.path.join(FIRMWARE, ".pio", "build")
SRC = os.path.join(WEB, "src")
DIST = os.path.join(WEB, "dist")
HOST = os.path.join(ROOT, "host")
# host/tools/make_manual.py writes both manuals here, as HTML with their PDFs, laid out
# as on the site: manual/bay-mud/, manual/workshop/, and pixel.ttf.
MANUALS = os.path.join(HOST, "out", "manual", "site")
# `make sim-web` in host/ builds Bay Mud and Sistra Cardputer for the browser here.
SIM = os.path.join(HOST, "out", "sim-web")
# `make synth-web` in host/ builds the synth alone for the preset editor here.
SYNTH_WASM = os.path.join(HOST, "out", "synth-web", "synth.wasm")
# The LFO device charts and setups, offered ready-made on the SD card page.
MIDI = os.path.join(ROOT, "midi")
# The demo projects and the Sistra demo's samples, offered on the SD card page.
DEMOS = os.path.join(ROOT, "demos")
# The repo's licence and the notices for the libraries in the firmware images, which go
# out with the images under licenses/.
LICENSES = {
    "LICENSE.txt": os.path.join(ROOT, "LICENSE"),
    "THIRD_PARTY_NOTICES.md": os.path.join(ROOT, "THIRD_PARTY_NOTICES.md"),
}

# The splash of each firmware, shown beside its checkbox.
IMAGES = {
    "baymud.gif": os.path.join(ROOT, "docs", "images", "splash.gif"),
    "workshop.gif": os.path.join(ROOT, "docs", "images", "cards-splash.gif"),
    "sistra.gif": os.path.join(ROOT, "docs", "images", "sistra-splash.gif"),
}


def parse_size(text):
    text = text.strip()
    if text.lower().startswith("0x"):
        return int(text, 16)
    if text[-1].upper() in "KM":
        return int(text[:-1]) * (1024 if text[-1].upper() == "K" else 1024 * 1024)
    return int(text)


def partitions(name="partitions.csv"):
    found = {}
    with open(os.path.join(FIRMWARE, name)) as fp:
        for line in fp:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            fields = [f.strip() for f in line.split(",")]
            if len(fields) >= 5:
                found[fields[0]] = (parse_size(fields[3]), parse_size(fields[4]))
    return found


def otadata_for_ota0(size):
    # The same image upload_slot.py writes: sequence 1 boots ota_0.
    seq = struct.pack("<I", 1)
    crc = binascii.crc32(seq, 0xFFFFFFFF) & 0xFFFFFFFF
    entry = seq + b"\xff" * 20 + b"\xff" * 4 + struct.pack("<I", crc)
    data = bytearray(b"\xff" * size)
    data[0 : len(entry)] = entry
    return bytes(data)


def read(env, name):
    path = os.path.join(BUILD, env, name)
    if not os.path.exists(path):
        raise SystemExit("build.py: %s is missing; run without --skip-build" % path)
    with open(path, "rb") as fp:
        return fp.read()


def git(*args):
    return subprocess.run(["git", "-C", ROOT, *args], capture_output=True, text=True,
                          check=True).stdout.strip()


def describe(data, path, offset):
    # esptool-js pads each image to 4 bytes with 0xff before checking its MD5 on the board.
    padded = data + b"\xff" * (-len(data) % 4)
    return {
        "path": path,
        "offset": offset,
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "md5": hashlib.md5(padded).hexdigest(),
    }


def bundle_midi(out):
    """Copies the repo's midi/ beside the SD card page, with an index of its charts, so the
    page offers them ready-made: each chart, and whether it has setups."""
    shutil.copytree(MIDI, out)
    charts = []
    for name in sorted(os.listdir(os.path.join(MIDI, "devices")), key=str.lower):
        if not name.lower().endswith(".csv"):
            continue
        setups = os.path.isfile(os.path.join(MIDI, "setups", name[:-4] + ".txt"))
        charts.append({"file": name, "size": os.path.getsize(os.path.join(MIDI, "devices", name)),
                       "setups": setups})
    with open(os.path.join(out, "index.json"), "w") as fp:
        json.dump({"charts": charts}, fp, indent=2)


def bundle_demos(out):
    """Copies the demo projects in demos/ beside the SD card page, laid out as on the card,
    with an index of each firmware's files: Bay Mud's project, and Sistra's samples and
    project. host/tools/make_demos.cpp makes the projects."""
    files = {"baymud": [], "sistra": []}
    for folder, _, names in os.walk(DEMOS):
        for name in sorted(names):
            if name.startswith(".") or name == "README.md":
                continue
            path = os.path.relpath(os.path.join(folder, name), DEMOS).replace(os.sep, "/")
            which = "baymud" if path.startswith("baymud/") else "sistra"
            files[which].append(path)
            os.makedirs(os.path.join(out, os.path.dirname(path)), exist_ok=True)
            shutil.copyfile(os.path.join(folder, name), os.path.join(out, path))
    for which in files:
        files[which].sort()
    with open(os.path.join(out, "index.json"), "w") as fp:
        json.dump(files, fp, indent=2)


def suite_version():
    """The version all three firmwares show, from firmware/components/ui/include/ui/version.h."""
    path = os.path.join(FIRMWARE, "components", "ui", "include", "ui", "version.h")
    with open(path) as fp:
        m = re.search(r'kSuiteVersion = "([^"]+)"', fp.read())
    if not m:
        raise SystemExit("build.py: no kSuiteVersion in %s" % path)
    return m.group(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--skip-build", action="store_true",
                        help="package the existing firmware/.pio/build outputs")
    parser.add_argument("--skip-manual", action="store_true",
                        help="package the manuals last made by host/tools/make_manual.py")
    parser.add_argument("--skip-sim", action="store_true",
                        help="package the simulator last made by make sim-web in host/")
    parser.add_argument("--skip-synth", action="store_true",
                        help="package the synth last made by make synth-web in host/")
    args = parser.parse_args()

    if not args.skip_build:
        # Clean first: an incremental build can miss source files added since the last one.
        for env in ("app", "cards", "sistra"):
            subprocess.run(["pio", "run", "-e", env, "-t", "clean"], cwd=FIRMWARE, check=True)
            subprocess.run(["pio", "run", "-e", env], cwd=FIRMWARE, check=True)

    table = partitions()
    for name in ("otadata", "factory", "ota_0"):
        if name not in table:
            raise SystemExit("build.py: no %s in partitions.csv" % name)
    otadata_offset, otadata_size = table["otadata"]

    if read("app", "partitions.bin") != read("cards", "partitions.bin"):
        raise SystemExit("build.py: app and cards were built with different partition tables")
    for env, slot in (("app", "factory"), ("cards", "ota_0")):
        size = len(read(env, "firmware.bin"))
        if size > table[slot][1]:
            raise SystemExit("build.py: %s's firmware.bin doesn't fit in %s" % (env, slot))

    sistra_table = partitions("partitions_sistra.csv")
    for name in ("otadata", "factory"):
        if name not in sistra_table:
            raise SystemExit("build.py: no %s in partitions_sistra.csv" % name)
    if len(read("sistra", "firmware.bin")) > sistra_table["factory"][1]:
        raise SystemExit("build.py: sistra's firmware.bin doesn't fit in its factory slot")
    sistra_otadata_offset, sistra_otadata_size = sistra_table["otadata"]

    files = {
        # app's bootloader is the one `pio run -e app -t upload` writes.
        "common/bootloader.bin": (read("app", "bootloader.bin"), 0x0),
        "common/partitions.bin": (read("app", "partitions.bin"), 0x8000),
        "common/otadata-factory.bin": (b"\xff" * otadata_size, otadata_offset),
        "common/otadata-ota0.bin": (otadata_for_ota0(otadata_size), otadata_offset),
        "baymud/firmware.bin": (read("app", "firmware.bin"), table["factory"][0]),
        "workshop/firmware.bin": (read("cards", "firmware.bin"), table["ota_0"][0]),
        # Sistra Cardputer's own set. Blank otadata, so an older one pointing at ota_0
        # doesn't stay behind.
        "sistra/bootloader.bin": (read("sistra", "bootloader.bin"), 0x0),
        "sistra/partitions.bin": (read("sistra", "partitions.bin"), 0x8000),
        "sistra/otadata.bin": (b"\xff" * sistra_otadata_size, sistra_otadata_offset),
        "sistra/firmware.bin": (read("sistra", "firmware.bin"), sistra_table["factory"][0]),
    }

    if os.path.exists(DIST):
        shutil.rmtree(DIST)
    shutil.copytree(SRC, DIST)
    for name, source in IMAGES.items():
        shutil.copyfile(source, os.path.join(DIST, name))
    os.makedirs(os.path.join(DIST, "licenses"))
    for name, source in LICENSES.items():
        shutil.copyfile(source, os.path.join(DIST, "licenses", name))
    bundle_midi(os.path.join(DIST, "sd", "midi"))
    bundle_demos(os.path.join(DIST, "sd", "demos"))

    # The manuals need reportlab, fonttools and Pillow, so they run outside -I.
    if not args.skip_manual:
        subprocess.run([sys.executable, "tools/make_manual.py"], cwd=HOST, check=True)
    if not os.path.isdir(MANUALS):
        raise SystemExit("build.py: %s is missing; run without --skip-manual" % MANUALS)
    # The manuals' folder mirrors the site: manual/ and the pixel font.
    shutil.copytree(MANUALS, DIST, dirs_exist_ok=True)

    # The simulator needs Emscripten (brew install emscripten).
    if not args.skip_sim:
        subprocess.run(["make", "sim-web"], cwd=HOST, check=True)
    if not os.path.isfile(os.path.join(SIM, "index.html")):
        raise SystemExit("build.py: %s is missing; run without --skip-sim" % SIM)
    shutil.copytree(SIM, os.path.join(DIST, "sim"))

    # The preset editor plays and reads presets with the board's synth (Emscripten too).
    if not args.skip_synth:
        subprocess.run(["make", "synth-web"], cwd=HOST, check=True)
    if not os.path.isfile(SYNTH_WASM):
        raise SystemExit("build.py: %s is missing; run without --skip-synth" % SYNTH_WASM)
    shutil.copyfile(SYNTH_WASM, os.path.join(DIST, "presets", "synth.wasm"))

    parts = {}
    for path, (data, offset) in files.items():
        out = os.path.join(DIST, "firmware", path)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "wb") as fp:
            fp.write(data)
        key = path.replace("/", "-").removesuffix(".bin")
        parts[key] = describe(data, "firmware/" + path, offset)

    manifest = {
        "version": suite_version(),
        "commit": git("rev-parse", "--short", "HEAD"),
        "dirty": bool(git("status", "--porcelain", "--", "firmware")),
        "built": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M UTC"),
        "parts": parts,
    }
    with open(os.path.join(DIST, "firmware", "manifest.json"), "w") as fp:
        json.dump(manifest, fp, indent=2)

    # For Cloudflare: always check for a newer page and firmware, so the two never mismatch.
    # The simulator's tasks are web workers sharing memory, which a browser only allows a
    # page that is cross-origin isolated; only sim/ is, so the rest can still link out.
    with open(os.path.join(DIST, "_headers"), "w") as fp:
        fp.write("/*\n  Cache-Control: no-cache\n")
        fp.write("/sim/*\n  Cross-Origin-Opener-Policy: same-origin\n"
                 "  Cross-Origin-Embedder-Policy: require-corp\n")

    print("web/dist is ready (commit %s%s)" % (manifest["commit"],
                                                 ", firmware has local changes" if manifest["dirty"] else ""))


if __name__ == "__main__":
    sys.exit(main())
