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
    python3 -I web/build.py --release out  # only the three firmwares, as release zips in out/
    python3 -I web/build.py --release out --only workshop-cardputer
                                           # only that release, built from what it needs
    python3 -I web/build.py --builds workshop-cardputer
                                           # the builds it needs, as JSON: ["app", "cards"]
    python3 -I web/build.py --skip-build --from-releases DIR
                                           # the site with the released firmwares: the zips
                                           # of each version in version.h, from DIR
    python3 -I web/build.py --versions     # each firmware's version, as JSON, and nothing else

Each firmware has its own version (firmware/components/ui/include/ui/version.h) and its
own releases. `--release` is what the Release workflow (.github/workflows/release.yml)
runs: a folder per firmware, out/<release name>/, each with the firmware's zip (its images,
the esptool command that writes them, and the licences), SHA256SUMS.txt, and the release's
title and notes, from the version's section of the changelog. The workflow builds and
publishes only the ones whose version is new, with --only. It takes --skip-build too, and
leaves web/dist alone.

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
import html.parser
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile

WEB = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(WEB)
FIRMWARE = os.path.join(ROOT, "firmware")
BUILD = os.path.join(FIRMWARE, ".pio", "build")
# The PlatformIO builds the flasher and the releases carry.
BUILDS = ("app", "cards", "sistra")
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


# With --from-releases, the images out of the release zips, by build: {"app": {"firmware.bin":
# data, ...}, ...}. read() takes them from here instead of firmware/.pio/build.
FROM_RELEASES = {}


def load_releases(folder):
    """Reads the images the site carries out of the release zips in `folder`, one for each
    firmware's version in version.h (<release name>-<version>.zip, as release() writes and
    the GitHub releases carry), so the site offers what was released, not what's on the
    branch. Each zip has the bootloader and partition table its build was made with."""
    versions = firmware_versions()
    for slug, _, images, _ in RELEASES:
        stem = "%s-%s" % (slug, versions[slug])
        path = os.path.join(folder, stem + ".zip")
        if not os.path.isfile(path):
            raise SystemExit("build.py: %s is missing" % path)
        env = RELEASE_BUILDS[slug]
        with zipfile.ZipFile(path) as zf:
            for source, inzip in images:
                name = os.path.basename(source)  # bootloader.bin, partitions.bin, firmware.bin
                if name.startswith("otadata"):
                    continue  # made here, not built
                FROM_RELEASES.setdefault(env, {})[name] = zf.read(stem + "/" + inzip)


def read(env, name):
    if FROM_RELEASES:
        if name not in FROM_RELEASES.get(env, {}):
            raise SystemExit("build.py: the release zips have no %s for %s" % (name, env))
        return FROM_RELEASES[env][name]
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


# Each firmware's release name, and the constant in version.h that holds its version.
VERSION_NAMES = {
    "bay-mud": "kBayMudVersion",
    "workshop-cardputer": "kWorkshopVersion",
    "sistra-cardputer": "kSistraVersion",
}


def firmware_versions():
    """Each firmware's version, by its release name: {"bay-mud": "0.3.0", ...}, from
    firmware/components/ui/include/ui/version.h, which their System pages show."""
    path = os.path.join(FIRMWARE, "components", "ui", "include", "ui", "version.h")
    with open(path) as fp:
        header = fp.read()
    versions = {}
    for release_name, constant in VERSION_NAMES.items():
        m = re.search(r'%s = "([^"]+)"' % constant, header)
        if not m:
            raise SystemExit("build.py: no %s in %s" % (constant, path))
        versions[release_name] = m.group(1)
    return versions


def firmware_files(builds=BUILDS):
    """Every image the flasher can write, by its path under firmware/, with its offset:
    {"baymud/firmware.bin": (data, 0x10000), ...}. Only those of the PlatformIO builds in
    `builds`, which the Release workflow limits to the firmwares it's releasing; cards'
    image goes with app's bootloader and partition table, so it needs app too. Checks the
    builds fit their slots."""
    files = {}
    if "cards" in builds and "app" not in builds:
        raise SystemExit("build.py: cards' images go with app's bootloader and partition table")
    if "app" in builds:
        table = partitions()
        for name in ("otadata", "factory", "ota_0"):
            if name not in table:
                raise SystemExit("build.py: no %s in partitions.csv" % name)
        otadata_offset, otadata_size = table["otadata"]

        if "cards" in builds and read("app", "partitions.bin") != read("cards", "partitions.bin"):
            raise SystemExit("build.py: app and cards were built with different partition tables")
        for env, slot in (("app", "factory"), ("cards", "ota_0")):
            if env not in builds:
                continue
            size = len(read(env, "firmware.bin"))
            if size > table[slot][1]:
                raise SystemExit("build.py: %s's firmware.bin doesn't fit in %s" % (env, slot))

        # app's bootloader is the one `pio run -e app -t upload` writes.
        files["common/bootloader.bin"] = (read("app", "bootloader.bin"), 0x0)
        files["common/partitions.bin"] = (read("app", "partitions.bin"), 0x8000)
        files["common/otadata-factory.bin"] = (b"\xff" * otadata_size, otadata_offset)
        files["common/otadata-ota0.bin"] = (otadata_for_ota0(otadata_size), otadata_offset)
        files["baymud/firmware.bin"] = (read("app", "firmware.bin"), table["factory"][0])
        if "cards" in builds:
            files["workshop/firmware.bin"] = (read("cards", "firmware.bin"), table["ota_0"][0])

    if "sistra" in builds:
        sistra_table = partitions("partitions_sistra.csv")
        for name in ("otadata", "factory"):
            if name not in sistra_table:
                raise SystemExit("build.py: no %s in partitions_sistra.csv" % name)
        if len(read("sistra", "firmware.bin")) > sistra_table["factory"][1]:
            raise SystemExit("build.py: sistra's firmware.bin doesn't fit in its factory slot")
        sistra_otadata_offset, sistra_otadata_size = sistra_table["otadata"]

        # Sistra Cardputer's own set. Blank otadata, so an older one pointing at ota_0
        # doesn't stay behind.
        files["sistra/bootloader.bin"] = (read("sistra", "bootloader.bin"), 0x0)
        files["sistra/partitions.bin"] = (read("sistra", "partitions.bin"), 0x8000)
        files["sistra/otadata.bin"] = (b"\xff" * sistra_otadata_size, sistra_otadata_offset)
        files["sistra/firmware.bin"] = (read("sistra", "firmware.bin"),
                                        sistra_table["factory"][0])
    return files


# What goes in each release zip: its name, the firmware's name, the images under firmware/
# with what they're called in the zip, and what flashing it does to the rest of the board.
# The slots are fixed by firmware/partitions.csv (docs/cards.md, "Two firmwares on one
# board"); the other firmware may or may not be there.
RELEASES = [
    ("bay-mud", "Bay Mud", [
        ("common/bootloader.bin", "bootloader.bin"),
        ("common/partitions.bin", "partitions.bin"),
        ("common/otadata-factory.bin", "otadata.bin"),
        ("baymud/firmware.bin", "bay-mud.bin"),
    ], "It goes in the board's first app slot and starts there. If Workshop Cardputer is in the\n"
       "second app slot, it stays, and Bay Mud's mode menu (Fn+`) restarts into it."),
    ("workshop-cardputer", "Workshop Cardputer", [
        ("common/bootloader.bin", "bootloader.bin"),
        ("common/partitions.bin", "partitions.bin"),
        ("common/otadata-ota0.bin", "otadata.bin"),
        ("workshop/firmware.bin", "workshop-cardputer.bin"),
    ], "It goes in the board's second app slot and starts there, on its own or next to Bay Mud.\n"
       "If Bay Mud is in the first app slot, it stays, and Fn+` restarts into it."),
    ("sistra-cardputer", "Sistra Cardputer", [
        ("sistra/bootloader.bin", "bootloader.bin"),
        ("sistra/partitions.bin", "partitions.bin"),
        ("sistra/otadata.bin", "otadata.bin"),
        ("sistra/firmware.bin", "sistra-cardputer.bin"),
    ], "It has the board to itself, with its own partition table: it replaces Bay Mud and\n"
       "Workshop Cardputer, and Bay Mud's presets and projects."),
]

# The PlatformIO build each release's firmware comes from.
RELEASE_BUILDS = {"bay-mud": "app", "workshop-cardputer": "cards", "sistra-cardputer": "sistra"}


def builds_for(release_names):
    """The PlatformIO builds the given releases need, in BUILDS order: each one's own, and
    app's for Workshop Cardputer, whose zip has Bay Mud's bootloader and partition table."""
    needed = {RELEASE_BUILDS[name] for name in release_names}
    if "cards" in needed:
        needed.add("app")
    return [env for env in BUILDS if env in needed]

SITE = "https://cardputer.philmill.dev/"


class ChangelogSection(html.parser.HTMLParser):
    """Turns one <section> of web/src/changes/index.html, by its id, into Markdown: its h2 as
    the title, and its paragraphs, headings and lists as the notes."""

    BLOCKS = {"p", "h3", "li"}

    def __init__(self, section_id):
        super().__init__()
        self.id = section_id
        self.depth = 0  # how deep inside the section, 0 when outside it
        self.title = ""
        self.blocks = []  # (kind, text)
        self.kind = None
        self.text = ""
        self.href = None

    def flush(self):
        text = " ".join(self.text.split())
        if self.kind == "h2":
            self.title = text
        elif self.kind and text:
            self.blocks.append((self.kind, text))
        self.kind, self.text = None, ""

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if self.depth == 0:
            if tag == "section" and attrs.get("id") == self.id:
                self.depth = 1
            return
        if tag == "section":
            self.depth += 1
        if tag in self.BLOCKS or tag == "h2":
            self.flush()
            self.kind = "dim" if tag == "p" and "dim" in attrs.get("class", "") else tag
        elif tag == "strong":
            self.text += "**"
        elif tag == "kbd":
            self.text += "`"
        elif tag == "a":
            self.href = attrs.get("href", "")
            self.text += "["

    def handle_endtag(self, tag):
        if self.depth == 0:
            return
        if tag == "section":
            self.depth -= 1
            if self.depth == 0:
                self.flush()
            return
        if tag in self.BLOCKS or tag == "h2":
            self.flush()
        elif tag == "strong":
            self.text += "**"
        elif tag == "kbd":
            self.text += "`"
        elif tag == "a" and self.href is not None:
            href = self.href
            if not re.match(r"[a-z]+:", href):
                href = SITE + "changes/" + href
                href = re.sub(r"changes/\.\./", "", href)
            self.text += "](%s)" % href
            self.href = None

    def handle_data(self, data):
        if self.depth and self.kind:
            self.text += data

    def markdown(self):
        out = []
        for kind, text in self.blocks:
            if kind == "h3":
                out += ["", "### " + text, ""]
            elif kind == "li":
                out.append("- " + text)
            elif kind == "dim":
                out += ["", "_%s_" % text, ""]
            else:
                out += ["", text, ""]
        return re.sub(r"\n{3,}", "\n\n", "\n".join(out)).strip() + "\n"


def changelog_notes(release_name, version):
    """The title and Markdown notes for a firmware's version, from its section of the
    changelog (id="workshop-cardputer-v0.4.0")."""
    with open(os.path.join(SRC, "changes", "index.html")) as fp:
        page = fp.read()
    section_id = "%s-v%s" % (release_name, version)
    section = ChangelogSection(section_id)
    section.feed(page)
    if not section.title or not section.blocks:
        raise SystemExit('build.py: the changelog has no section id="%s"' % section_id)
    return section.title, section.markdown()


def flash_readme(name, version, images, offsets, note):
    args = " ".join("0x%x %s" % (offsets[source], inzip) for source, inzip in images)
    return """{name} {version}, for the M5Stack Cardputer-ADV.

The easiest way to flash it is the web flasher at {site}, in Chrome or Edge.

To flash these files with esptool instead, put the board in download mode (Fn+b on a
running board, or hold G0 while plugging in USB), then run this from this folder:

    esptool.py --chip esp32s3 write_flash {args}

{note}

Settings (nvs) and everything on the SD card are left as they are.

The firmware is under the MIT License (LICENSE.txt), and contains the libraries listed in
THIRD_PARTY_NOTICES.md, under their own licences. Source:
https://github.com/philmillman/cardputer-suite
""".format(name=name, version=version, site=SITE, args=args, note=note)


def release(out, only=None):
    """Writes each firmware's release to out/<release name>/: its zip, SHA256SUMS.txt,
    title.txt and notes.md. With `only`, just those releases, from just the builds they
    need."""
    versions = firmware_versions()
    releases = [r for r in RELEASES if only is None or r[0] in only]
    files = firmware_files(builds_for(r[0] for r in releases))
    offsets = {path: offset for path, (_, offset) in files.items()}
    for slug, name, images, note in releases:
        version = versions[slug]
        title, notes = changelog_notes(slug, version)
        folder = os.path.join(out, slug)
        os.makedirs(folder, exist_ok=True)
        stem = "%s-%s" % (slug, version)
        path = os.path.join(folder, stem + ".zip")
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as zf:
            for source, inzip in images:
                zf.writestr(stem + "/" + inzip, files[source][0])
            zf.writestr(stem + "/README.txt", flash_readme(name, version, images, offsets, note))
            zf.write(os.path.join(ROOT, "LICENSE"), stem + "/LICENSE.txt")
            zf.write(os.path.join(ROOT, "THIRD_PARTY_NOTICES.md"),
                     stem + "/THIRD_PARTY_NOTICES.md")
        with open(path, "rb") as fp:
            digest = hashlib.sha256(fp.read()).hexdigest()
        with open(os.path.join(folder, "SHA256SUMS.txt"), "w") as fp:
            fp.write("%s  %s\n" % (digest, stem + ".zip"))
        with open(os.path.join(folder, "title.txt"), "w") as fp:
            fp.write("%s %s: %s\n" % (name, version, title))
        with open(os.path.join(folder, "notes.md"), "w") as fp:
            fp.write(notes)
            fp.write("\n## Flashing\n\n"
                     "The easiest way is the web flasher at [cardputer.philmill.dev](%s), in "
                     "Chrome or Edge. The zip below holds the firmware's images and the esptool "
                     "command that writes them, in its README.txt. %s\n"
                     % (SITE, " ".join(note.split())))
        print("%s is ready: %s %s: %s" % (folder, name, version, title))


def names_list(text):
    """A comma-separated list of release names, as --only and --builds take them."""
    names = [name for name in text.split(",") if name]
    for name in names:
        if name not in RELEASE_BUILDS:
            raise argparse.ArgumentTypeError("no release named %s (%s)"
                                             % (name, ", ".join(RELEASE_BUILDS)))
    return names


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
    parser.add_argument("--release", metavar="DIR",
                        help="write only the three firmwares, as release zips, to DIR")
    parser.add_argument("--only", metavar="NAMES", type=names_list,
                        help="with --release, only these releases (bay-mud,sistra-cardputer)")
    parser.add_argument("--builds", metavar="NAMES", type=names_list,
                        help="print the PlatformIO builds these releases need as JSON, "
                             "and do nothing else")
    parser.add_argument("--from-releases", metavar="DIR",
                        help="take the firmwares from the release zips in DIR, with --skip-build")
    parser.add_argument("--versions", action="store_true",
                        help="print each firmware's version as JSON, and do nothing else")
    args = parser.parse_args()

    if args.versions:
        print(json.dumps(firmware_versions()))
        return
    if args.builds is not None:
        print(json.dumps(builds_for(args.builds)))
        return
    if args.only is not None and not args.release:
        raise SystemExit("build.py: --only goes with --release")

    if args.from_releases:
        if not args.skip_build or args.release:
            raise SystemExit("build.py: --from-releases goes with --skip-build, for the site")
        load_releases(args.from_releases)
    elif not args.skip_build:
        # Clean first: an incremental build can miss source files added since the last one.
        for env in builds_for(args.only) if args.only is not None else BUILDS:
            subprocess.run(["pio", "run", "-e", env, "-t", "clean"], cwd=FIRMWARE, check=True)
            subprocess.run(["pio", "run", "-e", env], cwd=FIRMWARE, check=True)

    if args.release:
        release(args.release, args.only)
        return

    files = firmware_files()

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
        # Each firmware's version, as the System page will show it, by its key in parts.
        "versions": {key: firmware_versions()[slug] for key, slug in
                     (("baymud", "bay-mud"), ("workshop", "workshop-cardputer"),
                      ("sistra", "sistra-cardputer"))},
        "commit": git("rev-parse", "--short", "HEAD"),
        # Released firmware is as it was released, whatever the checkout has.
        "dirty": not FROM_RELEASES and bool(git("status", "--porcelain", "--", "firmware")),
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
