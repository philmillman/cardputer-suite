#!/usr/bin/env python3
"""Objective checks on rendered WAVs, for what can be judged without listening.

Finds clicks (a sample jump far above what's nearby) and dropouts (sudden silence
in the middle of a take). This can't say whether something sounds good.
"""
import array
import sys
import wave


def analyze(path):
    with wave.open(path) as w:
        rate = w.getframerate()
        samples = array.array("h", w.readframes(w.getnframes()))
    window = int(rate * 0.01)
    # How sharply the signal changes direction, per sample.
    curve = [abs(samples[i] - 2 * samples[i - 1] + samples[i - 2]) for i in range(2, len(samples))]
    clicks = []
    for start in range(window, len(curve) - window, window):
        here = max(curve[start:start + window])
        nearby = sorted(curve[start - window:start] + curve[start + window:start + 2 * window])
        typical = nearby[int(len(nearby) * 0.95)] if nearby else 0
        if here > 3000 and here > 8 * max(typical, 1):
            clicks.append((round(start / rate, 2), here, typical))

    rms = []
    for start in range(0, len(samples) - window, window):
        chunk = samples[start:start + window]
        rms.append((sum(s * s for s in chunk) / len(chunk)) ** 0.5)
    last_sound = max((i for i, r in enumerate(rms) if r > 20), default=0)
    dropouts = [
        round(i * window / rate, 2)
        for i in range(10, last_sound)
        if rms[i] < 2 and rms[i - 1] > 300
    ]
    print(f"{path.split('/')[-1]:32} clicks {len(clicks):3}  dropouts {len(dropouts):2}  "
          f"sound ends {last_sound * window / rate:5.1f}s  worst {clicks[:3]}")


for p in sys.argv[1:]:
    analyze(p)
