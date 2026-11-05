#!/usr/bin/env python3
"""Simulates a Fishman TriplePlay, since none is available during development.

Each scenario produces timed MIDI that follows what's published about the pickup:
mono mode uses one channel per string with per-string pitch bend, and poly mode
uses a single channel. It can't reproduce the real pickup's tracking, so treat
this as a test of the firmware's input handling and not of the guitar itself.

  tripleplay_sim.py list
  tripleplay_sim.py dump strum_mono events.txt     # for render_wav, no dependencies
  tripleplay_sim.py ports                          # needs: pip install mido python-rtmidi
  tripleplay_sim.py play strum_mono "Cardputer"    # same, sends real MIDI in real time
"""
import random
import sys
import time

# Channel 0 is the high E string here. The real pickup's order is unconfirmed,
# which is why the firmware has a reverse-strings setting.
OPEN_STRINGS = [64, 59, 55, 50, 45, 40]
NOTE_ON, NOTE_OFF, CC, BEND = 0x90, 0x80, 0xB0, 0xE0


class Take:
    def __init__(self):
        self.events = []

    def add(self, ms, status, d1, d2):
        self.events.append((float(ms), status, d1, d2))

    def note(self, ms, length, channel, note, velocity=90):
        self.add(ms, NOTE_ON | channel, note, velocity)
        self.add(ms + length, NOTE_OFF | channel, note, 0)

    def bend(self, ms, channel, value):
        v = max(0, min(16383, int(value) + 8192))
        self.add(ms, BEND | channel, v & 0x7F, v >> 7)

    def sorted(self):
        return sorted(self.events, key=lambda e: e[0])


def chord_mono(take, ms, frets, length, strum_ms=18, velocity=88):
    """frets lists high E to low E, with None for a string that isn't played."""
    order = [i for i in range(5, -1, -1) if frets[i] is not None]
    for position, string in enumerate(order):
        take.note(ms + position * strum_ms, length, string, OPEN_STRINGS[string] + frets[string],
                  velocity - position * 2)


CHORDS = {
    "Em": [0, 0, 0, 2, 2, 0],
    "C": [0, 1, 0, 2, 3, None],
    "G": [3, 0, 0, 0, 2, 3],
    "D": [2, 3, 2, 0, None, None],
}


def strum_mono():
    take = Take()
    for bar, name in enumerate(["Em", "C", "G", "D", "Em"]):
        chord_mono(take, 200 + bar * 2400, CHORDS[name], 2200)
    return take.sorted()


def riff_with_bends():
    """Single notes on separate strings with a bend on only one of them."""
    take = Take()
    take.note(100, 3000, 5, 40, 95)  # a low drone keeps ringing under the bend
    t = 300
    for note, length in [(62, 300), (64, 300), (67, 500), (64, 300), (62, 600)]:
        take.note(t, length, 1, note, 90)
        t += length
    take.note(t, 1600, 1, 67, 100)
    for step in range(50):  # a slow two-semitone bend, in small steps like a real bend
        take.bend(t + 200 + step * 12, 1, step / 50 * (8192 / 6))
    take.bend(t + 1650, 1, 0)
    return take.sorted()


def poly_chords():
    """Poly mode: every string arrives on channel 0."""
    take = Take()
    for bar, name in enumerate(["Em", "C", "G", "D"]):
        ms = 200 + bar * 2400
        frets = CHORDS[name]
        order = [i for i in range(5, -1, -1) if frets[i] is not None]
        for position, string in enumerate(order):
            take.note(ms + position * 18, 2200, 0, OPEN_STRINGS[string] + frets[string], 85)
    return take.sorted()


def glitchy_mono():
    """Stress case for tracking problems: wrong pitches at attacks, ghost notes,
    and a note repeated before its off. Fixed seed, so runs are repeatable."""
    rng = random.Random(7)
    take = Take()
    t = 200.0
    for _ in range(40):
        string = rng.randrange(6)
        note = OPEN_STRINGS[string] + rng.randrange(0, 13)
        if rng.random() < 0.5:
            wrong = note + rng.choice([-12, -1, 1, 12])
            take.note(t, rng.uniform(3, 9), string, wrong, rng.randrange(20, 60))
        length = rng.uniform(80, 500)
        take.note(t + 10, length, string, note, rng.randrange(40, 120))
        if rng.random() < 0.3:
            take.note(t + rng.uniform(20, 200), rng.uniform(2, 20), rng.randrange(6),
                      rng.randrange(40, 90), rng.randrange(1, 15))
        t += rng.uniform(60, 350)
    return take.sorted()


SCENARIOS = {
    "strum_mono": strum_mono,
    "riff_with_bends": riff_with_bends,
    "poly_chords": poly_chords,
    "glitchy_mono": glitchy_mono,
}


def dump(events, path):
    with open(path, "w") as f:
        for ms, status, d1, d2 in events:
            f.write(f"{ms:.2f} {status} {d1} {d2}\n")


def play(events, port_name):
    import mido  # only needed for real-time playback

    names = [n for n in mido.get_output_names() if port_name.lower() in n.lower()]
    if not names:
        sys.exit(f"No MIDI output matches {port_name!r}. Available: {mido.get_output_names()}")
    with mido.open_output(names[0]) as port:
        start = time.monotonic()
        for ms, status, d1, d2 in events:
            delay = start + ms / 1000.0 - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            port.send(mido.Message.from_bytes([status, d1, d2]))


def main(argv):
    if len(argv) >= 2 and argv[1] == "list":
        print("\n".join(SCENARIOS))
    elif len(argv) >= 2 and argv[1] == "ports":
        import mido

        print("\n".join(mido.get_output_names()))
    elif len(argv) == 4 and argv[1] == "dump" and argv[2] in SCENARIOS:
        dump(SCENARIOS[argv[2]](), argv[3])
    elif len(argv) == 4 and argv[1] == "play" and argv[2] in SCENARIOS:
        play(SCENARIOS[argv[2]](), argv[3])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
