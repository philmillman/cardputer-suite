#!/usr/bin/env python3
"""Makes the Sistra demo's samples, in demos/samples/demo, from public domain and CC0
recordings on Wikimedia Commons. Run from host/:

    python3 -I tools/make_demo_samples.py [--cache DIR]

Each recording is downloaded (or taken from --cache, a folder of earlier downloads), checked
against the SHA-1 Commons gives for it, cut to one hit, faded, normalised, and written as
16-bit mono at 32kHz, what Sistra's pool holds, so the board loads them as they are. It
also writes CREDITS.txt beside them. Needs ffmpeg, which does the decoding.

The demo project that plays them is made by `make demos` (tools/make_demos.cpp).
"""
import argparse
import array
import hashlib
import pathlib
import subprocess
import sys
import urllib.parse
import urllib.request
import wave

RATE = 32000
ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
OUT = ROOT / "demos" / "samples" / "demo"
COMMONS = "https://upload.wikimedia.org/wikipedia/commons/"

# name, Commons file, its upload path, SHA-1, licence, author, start and end seconds, fade
# out in seconds, peak to normalise to (dBFS).
SOURCES = [
    ("kick", "Cr78.ogg", "2/22/Cr78.ogg", "3994ddcced353280c08bcaed85c538bde5002f9a",
     "Public domain", "Ianmacm (a Roland CR-78 pattern)", 0.780, 1.030, 0.06, -1.0),
    ("hat closed", "Cr78.ogg", "2/22/Cr78.ogg", "3994ddcced353280c08bcaed85c538bde5002f9a",
     "Public domain", "Ianmacm (a Roland CR-78 pattern)", 0.280, 0.405, 0.04, -3.0),
    ("snare", "Ba_dum_bum_stings.ogg", "d/df/Ba_dum_bum_stings.ogg",
     "3e810c1472f77e15d8b8cd44ea7ba9ff750b3d25", "CC0", "eggsandwichent, via Freesound",
     4.225, 4.490, 0.06, -1.0),
    ("hat open", "Cymbal_sounds.ogg", "6/65/Cymbal_sounds.ogg",
     "aadb44ad90ab47eac2aa0e924be45e72f1d4d6dd", "Public domain", "aradlaw, via PDsounds",
     0.430, 1.600, 0.70, -4.0),
    ("claves", "Claves.ogg", "c/c9/Claves.ogg", "55a347f56381a11c2670f8e02deef7052a5b3497",
     "Public domain", "Wikipedia user wikipedia-ce", 4.065, 4.600, 0.15, -2.0),
    ("bell", "Gong_or_bell_vibrant_(short).ogg", "4/42/Gong_or_bell_vibrant_%28short%29.ogg",
     "1f59feca1770dafa77cccecf0bf38ed17df85d53", "CC0", "stephan, via PDsounds",
     0.280, 3.500, 1.20, -2.0),
    ("kantele", "DIY_kantele_sample_raw.ogg", "3/3e/DIY_kantele_sample_raw.ogg",
     "298a5605c7deda595c09b9a3b5ffb057276aaed1", "CC0", "Olli Niemitalo",
     43.150, 46.500, 1.00, -2.0),
    ("saturn", "Saturn_sound.ogg", "d/d4/Saturn_sound.ogg",
     "61e685ac1c6b8e95c67ed354fe58f39d9ab1ed94", "Public domain",
     "NASA/JPL/University of Iowa (Cassini's radio and plasma wave instrument)",
     5.0, 11.0, 0.30, -3.0),
]


def fetch(file, upload, sha1, cache):
    """The recording's bytes, from the cache or Commons, checked against its SHA-1."""
    if cache:
        path = pathlib.Path(cache) / file
        if path.is_file():
            data = path.read_bytes()
            if hashlib.sha1(data).hexdigest() == sha1:
                return data
    request = urllib.request.Request(COMMONS + upload, headers={"User-Agent": "make-demo-samples/1"})
    with urllib.request.urlopen(request, timeout=60) as response:
        data = response.read()
    if hashlib.sha1(data).hexdigest() != sha1:
        raise SystemExit(f"{file}: not the file Commons lists (SHA-1 differs)")
    if cache:
        pathlib.Path(cache).mkdir(parents=True, exist_ok=True)
        (pathlib.Path(cache) / file).write_bytes(data)
    return data


def decode(data, start, end):
    """The cut, as mono floats at RATE, decoded by ffmpeg from stdin."""
    result = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", "pipe:0", "-ss", f"{start:.3f}", "-to", f"{end:.3f}",
         "-ac", "1", "-ar", str(RATE), "-f", "f32le", "pipe:1"],
        input=data, capture_output=True, check=True)
    samples = array.array("f")
    samples.frombytes(result.stdout)
    return samples


def shape(samples, fade_out, peak_db):
    """A 2ms fade in, a fade out of `fade_out` seconds, then the peak brought to `peak_db`."""
    n = len(samples)
    fade_in = min(n, int(RATE * 0.002))
    for i in range(fade_in):
        samples[i] *= i / fade_in
    tail = min(n, int(RATE * fade_out))
    for i in range(tail):
        samples[n - tail + i] *= (1.0 - i / tail) ** 2
    peak = max((abs(s) for s in samples), default=0.0)
    if peak > 0:
        gain = 10 ** (peak_db / 20) / peak
        for i in range(n):
            samples[i] *= gain
    return samples


def write(path, samples):
    pcm = array.array("h", (max(-32768, min(32767, round(s * 32767))) for s in samples))
    if sys.byteorder != "little":
        pcm.byteswap()
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(pcm.tobytes())


def main():
    parser = argparse.ArgumentParser(description="Make the Sistra demo's samples.")
    parser.add_argument("--cache", help="a folder of earlier downloads, used and filled")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    credits = [
        "Sistra Cardputer demo samples",
        "",
        "Cut from public domain and CC0 recordings on Wikimedia Commons, converted to 16-bit",
        "mono at 32kHz by host/tools/make_demo_samples.py in the Cardputer Suite repo.",
        "",
    ]
    total = 0.0
    for name, file, upload, sha1, licence, author, start, end, fade, peak in SOURCES:
        samples = shape(decode(fetch(file, upload, sha1, args.cache), start, end), fade, peak)
        write(OUT / f"{name}.wav", samples)
        seconds = len(samples) / RATE
        total += seconds
        print(f"{name}.wav: {seconds:.2f}s from {file} {start:.3f}-{end:.3f}")
        page = "https://commons.wikimedia.org/wiki/File:" + urllib.parse.quote(file)
        credits += [f"{name}.wav", f"  {page}", f"  {licence}. {author}.", f"  Cut {start:.3f}s to {end:.3f}s.", ""]
    (OUT / "CREDITS.txt").write_text("\n".join(credits))
    print(f"{total:.1f}s in all, {total * RATE * 2 / 1e6:.2f}MB in Sistra's pool")


if __name__ == "__main__":
    main()
