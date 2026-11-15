#!/usr/bin/env python3
"""Fills an SD card (or any folder) with the Workshop Computer card catalogue and firmwares.

The Cardputer reads these from its SD card, so it can write cards without WiFi. Run it
with the SD card's top folder:

    python3 tools/fetch_cards.py /Volumes/SDCARD
    python3 tools/fetch_cards.py /Volumes/SDCARD --only "Simple MIDI" --dry-run

It writes, under <root>/wscards/:

    cards.json          the catalogue, exactly as downloaded
    fingerprints.json   the card-identifying fingerprints, exactly as downloaded
    uf2/<sha256>.uf2    one per firmware, named by the catalogue's sha256
    local/              left empty, for your own files

and deletes wscards/index.txt when cards.json was written or changed, since the
Cardputer rebuilds that index from cards.json itself.

Every firmware is downloaded to a .part file, hashed while it streams, and only renamed
into place when the hash matches the catalogue. One already on disk with the right hash
is not downloaded again. Only https URLs on raw.githubusercontent.com or github.com are
fetched, since the catalogue is data off the network.

The firmwares belong to their authors and carry their own licences (the catalogue lists
each card's). This script downloads them from the official repository for personal use,
and nothing it downloads is committed to this repo.

Exit code is 1 when a download failed or a hash didn't match, 0 otherwise.
"""
import argparse
import hashlib
import json
import pathlib
import re
import sys
import time
import urllib.parse
import urllib.request

CATALOGUE_URL = "https://computer.musicthing.co.uk/cards.json"
FINGERPRINTS_URL = "https://computer.musicthing.co.uk/firmware-fingerprints.json"
ALLOWED_HOSTS = ("raw.githubusercontent.com", "github.com")
USER_AGENT = "fetch-cards/1"
TIMEOUT = 30
RETRIES = 2
PAUSE = 2.0
CHUNK = 64 * 1024
HEX64 = re.compile(r"^[0-9a-fA-F]{64}$")


def fetch(url):
    """Gets a whole URL into memory, with retries. Raises on failure."""
    last = None
    for attempt in range(RETRIES + 1):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(request, timeout=TIMEOUT) as response:
                return response.read()
        except OSError as error:  # URLError and timeouts are OSErrors
            last = error
            if attempt < RETRIES:
                time.sleep(PAUSE)
    raise last


def hash_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(CHUNK), b""):
            digest.update(chunk)
    return digest.hexdigest()


def check_url(url):
    """Returns None when the URL is fine to fetch, else the reason it isn't."""
    if not isinstance(url, str):
        return "no url"
    parts = urllib.parse.urlsplit(url)
    if parts.scheme != "https":
        return "not https"
    if parts.hostname not in ALLOWED_HOSTS:
        return f"host {parts.hostname} not allowed"
    return None


def wanted(card, only):
    """True when the card's id or title contains one of the --only strings."""
    if not only:
        return True
    text = f"{card.get('id', '')}\n{card.get('title', '')}".lower()
    return any(o.lower() in text for o in only)


def entries(catalogue, only):
    """Yields (title, firmware dict) for each firmware of each wanted card."""
    cards = catalogue.get("cards") if isinstance(catalogue, dict) else None
    for card in cards or []:
        if not isinstance(card, dict) or not wanted(card, only):
            continue
        title = str(card.get("title") or card.get("id") or "?")
        downloads = card.get("uf2_downloads")
        if not isinstance(downloads, list):
            continue
        for fw in downloads:
            if isinstance(fw, dict):
                yield title, fw


def download(url, part, expected, max_bytes):
    """Streams url into `part`, hashing as it goes. Returns (status, size, detail).

    status is "ok", "skipped" or "failed". The caller removes `part`.
    """
    last = "unknown error"
    for attempt in range(RETRIES + 1):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(request, timeout=TIMEOUT) as response:
                length = response.headers.get("Content-Length")
                if max_bytes is not None and length and int(length) > max_bytes:
                    return "skipped", int(length), f"{int(length) / 1e6:.1f} MB over limit"
                digest = hashlib.sha256()
                size = 0
                with open(part, "wb") as f:
                    while True:
                        chunk = response.read(CHUNK)
                        if not chunk:
                            break
                        size += len(chunk)
                        if max_bytes is not None and size > max_bytes:
                            return "skipped", size, "over limit"
                        digest.update(chunk)
                        f.write(chunk)
            if digest.hexdigest() != expected:
                return "failed", size, "hash mismatch"
            return "ok", size, ""
        except (OSError, ValueError) as error:
            last = f"{type(error).__name__}: {error}"
            if attempt < RETRIES:
                time.sleep(PAUSE)
    return "failed", 0, last


def write_json(path, data, dry_run):
    """Writes the bytes unless they're already there. True when the file changed."""
    if path.exists() and path.read_bytes() == data:
        return False
    if not dry_run:
        path.write_bytes(data)
    return True


def fetch_firmware(title, fw, uf2_dir, args, seen, stats):
    name = str(fw.get("name") or "?")
    label = f"{title} / {name}"
    sha = fw.get("sha256")
    if not isinstance(sha, str) or not HEX64.match(sha):
        stats["skipped"].append((label, "no valid sha256"))
        print(f"{label}: skipped (no valid sha256)")
        return
    sha = sha.lower()
    if sha in seen:
        stats["dupes"] += 1
        print(f"{label}: already there (same hash as another entry)")
        return
    seen.add(sha)
    reason = check_url(fw.get("url"))
    if reason:
        stats["skipped"].append((label, reason))
        print(f"{label}: skipped ({reason})")
        return
    if args.skip_16mb and str(fw.get("flash_size", "")).lower() == "16mb":
        stats["skipped"].append((label, "16mb"))
        print(f"{label}: skipped (16mb)")
        return
    target = uf2_dir / f"{sha}.uf2"
    if target.is_file() and hash_file(target) == sha:
        stats["there"] += 1
        print(f"{label}: {target.stat().st_size} bytes, already there")
        return
    if args.dry_run:
        stats["would"] += 1
        print(f"{label}: would download")
        return
    max_bytes = int(args.max_mb * 1000000) if args.max_mb else None
    part = uf2_dir / f"{sha}.uf2.part"
    try:
        status, size, detail = download(fw["url"], part, sha, max_bytes)
        if status == "ok":
            part.replace(target)
            stats["ok"] += 1
            print(f"{label}: {size} bytes, ok")
        elif status == "skipped":
            stats["skipped"].append((label, detail))
            print(f"{label}: skipped ({detail})")
        else:
            stats["failed"].append((label, detail))
            print(f"{label}: {size} bytes, FAILED ({detail})")
    finally:
        if part.exists():
            part.unlink()


def main(argv=None):
    parser = argparse.ArgumentParser(description="Fill an SD card with Workshop Computer cards.")
    parser.add_argument("root", help="the SD card's top folder")
    parser.add_argument("--no-firmware", action="store_true", help="catalogue only")
    parser.add_argument("--only", action="append", default=[], metavar="TEXT",
                        help="only cards whose id or title contains TEXT (repeatable)")
    parser.add_argument("--skip-16mb", action="store_true", help="skip 16mb firmwares")
    parser.add_argument("--max-mb", type=float, default=None, metavar="N",
                        help="skip any single firmware bigger than N MB")
    parser.add_argument("--dry-run", action="store_true", help="write nothing")
    parser.add_argument("--prune", action="store_true",
                        help="delete uf2 files no longer in the catalogue")
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root)
    if not root.is_dir():
        print(f"{root} is not a folder", file=sys.stderr)
        return 1
    base = root / "wscards"
    uf2_dir = base / "uf2"
    stats = {"ok": 0, "there": 0, "would": 0, "dupes": 0, "skipped": [], "failed": []}

    try:
        cards_bytes = fetch(CATALOGUE_URL)
        prints_bytes = fetch(FINGERPRINTS_URL)
        catalogue = json.loads(cards_bytes)
        json.loads(prints_bytes)
    except (OSError, ValueError) as error:
        print(f"couldn't get the catalogue: {error}", file=sys.stderr)
        return 1

    if not args.dry_run:
        for d in (base, uf2_dir, base / "local"):
            d.mkdir(parents=True, exist_ok=True)
    cards_changed = write_json(base / "cards.json", cards_bytes, args.dry_run)
    write_json(base / "fingerprints.json", prints_bytes, args.dry_run)
    print(f"cards.json: {len(cards_bytes)} bytes" + (" (new)" if cards_changed else " (unchanged)"))
    index = base / "index.txt"
    if cards_changed and index.exists():
        print("index.txt: " + ("would delete" if args.dry_run else "deleted"))
        if not args.dry_run:
            index.unlink()

    seen = set()
    if not args.no_firmware:
        try:
            for title, fw in entries(catalogue, args.only):
                fetch_firmware(title, fw, uf2_dir, args, seen, stats)
        except KeyboardInterrupt:
            print("interrupted", file=sys.stderr)
            return 1

    # Every hash in the whole catalogue, so --only doesn't make the rest look stale.
    known = set()
    for _, fw in entries(catalogue, []):
        sha = fw.get("sha256")
        if isinstance(sha, str) and HEX64.match(sha):
            known.add(sha.lower())
    stale = []
    if uf2_dir.is_dir():
        stale = [p for p in uf2_dir.glob("*.uf2") if p.stem not in known]
    if stale and args.prune and not args.dry_run:
        for p in stale:
            p.unlink()

    total = 0
    if uf2_dir.is_dir():
        total = sum(p.stat().st_size for p in uf2_dir.glob("*.uf2"))
    print()
    print(f"downloaded {stats['ok']}, already there {stats['there']}, "
          f"duplicate hashes {stats['dupes']}, would download {stats['would']}, "
          f"skipped {len(stats['skipped'])}, failed {len(stats['failed'])}")
    print(f"{total} bytes ({total / 1e6:.1f} MB) in {uf2_dir}")
    for label, why in stats["skipped"]:
        print(f"  skipped: {label} ({why})")
    for label, why in stats["failed"]:
        print(f"  FAILED: {label} ({why})")
    if stale:
        if args.prune and not args.dry_run:
            print(f"pruned {len(stale)} file(s) not in the catalogue")
        else:
            print(f"{len(stale)} file(s) in uf2/ are not in the catalogue (--prune removes them)")
    return 1 if stats["failed"] else 0


if __name__ == "__main__":
    sys.exit(main())
