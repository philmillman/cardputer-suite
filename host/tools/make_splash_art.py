#!/usr/bin/env python3
"""Generates the splash art header: the Bay Mud logo as a 1-bit bitmap, and the red skull
as 4-bit pixel art drawn from shapes.

    python3 -I tools/make_splash_art.py ../firmware/components/ui/assets/bay-mud-logo.jpg \\
        ../firmware/components/ui/src/splash_art.h [preview.png]

Needs Pillow. The preview, if asked for, shows both at 4x on black.
"""
import math
import sys

from PIL import Image

LOGO_HEIGHT = 100

# Skull pixel codes. 0 is transparent; splash.cpp maps the rest to palette colours.
CODES = {
    ".": 0,
    "R": 1,  # red
    "h": 2,  # highlight
    "w": 3,  # gloss
    "d": 4,  # shade
    "o": 5,  # outline
    "k": 6,  # inside
    "g": 7,  # mint mark on the lid
    "G": 8,  # its light edge
}
PREVIEW_RGB = {
    0: (0, 0, 0),
    1: (0xD9, 0x1F, 0x1A),
    2: (0xFF, 0x5C, 0x48),
    3: (0xFF, 0xD8, 0xD0),
    4: (0x8E, 0x0F, 0x10),
    5: (0x4A, 0x06, 0x08),
    6: (0x2A, 0x04, 0x06),
    7: (0x00, 0xFF, 0xC8),
    8: (0xC8, 0xFF, 0xF0),
}

SKULL_W = 64
SKULL_H = 72
SPLIT = 21  # the crack is around this row


def crack_row(x):
    """Where the lid breaks from the head, per column. Seen from slightly above, a line
    around the head curves down toward the front, nearest us, and up toward the back; the
    break adds a jagged edge to that."""
    zig = [0, -1, -2, -1, 1, 2, 0, -1, 1, 2, 1, -1, -2, 0, 1]
    curve = 23.0 - 7.0 * ((x - 20.0) / 44.0) ** 2
    return round(curve) + zig[(x * 7 // 5) % len(zig)]


def logo_bitmap(path):
    img = Image.open(path).convert("RGB")
    # Mint on black: the green channel separates them cleanly.
    green = img.getchannel("G")
    box = green.point(lambda v: 255 if v > 100 else 0).getbbox()
    green = green.crop(box)
    w = round(green.width * LOGO_HEIGHT / green.height)
    small = green.resize((w, LOGO_HEIGHT), Image.LANCZOS)
    return [[1 if small.getpixel((x, y)) > 110 else 0 for x in range(w)]
            for y in range(LOGO_HEIGHT)]


def inside_skull(x, y):
    """The silhouette, in three-quarter view facing left. The cranium swells up and back,
    to the right; the face is a profile on the left: brow, the dip under the cheekbone,
    the teeth pushing forward, and the chin rounding back."""
    if ((x - 35.5) / 28.5) ** 2 + ((y - 27.0) / 26.5) ** 2 <= 1.0:
        return True
    if not 30 <= y <= 70:
        return False
    # The front edge, top to bottom.
    profile = [
        (30, 5.0), (34, 4.0), (37, 4.5), (41, 6.0), (45, 7.5), (49, 8.5),
        (52, 7.5), (56, 6.5), (60, 6.5), (63, 7.5), (66, 9.5), (68, 12.0), (70, 16.0),
    ]
    left = profile[-1][1]
    for (y0, x0), (y1, x1) in zip(profile, profile[1:]):
        if y0 <= y <= y1:
            left = x0 + (x1 - x0) * (y - y0) / (y1 - y0)
            break
    # The back edge: the side of the head, then the jaw dropping from the ear and turning
    # forward at its angle.
    if y < 54:
        right = 55.0 - (y - 30) * 0.35
    elif y <= 64:
        right = 46.5 - (y - 54) * 0.25
    else:
        right = 44.0 - (y - 64) * 3.6
    return left <= x <= right


def skull_art():
    grid = [["." for _ in range(SKULL_W)] for _ in range(SKULL_H)]
    for y in range(SKULL_H):
        for x in range(SKULL_W):
            if not inside_skull(x, y):
                continue
            # Light from the top left falls on the face; the back of the head is in shade.
            nx = (x - 30.0) / 30.0
            ny = (y - 30.0) / 36.0
            light = -0.70 * nx - 0.70 * ny
            checker = (x + y) % 2 == 0
            if light > 0.55:
                c = "h"
            elif light > 0.38:
                c = "h" if checker else "R"
            elif light > -0.22:
                c = "R"
            elif light > -0.40:
                c = "d" if checker else "R"
            else:
                c = "d"
            grid[y][x] = c

    def fill(test, code):
        for y in range(SKULL_H):
            for x in range(SKULL_W):
                if grid[y][x] != "." and test(x, y):
                    grid[y][x] = code

    def ellipse(px, py, rx, ry):
        return lambda x, y: ((x - px) / rx) ** 2 + ((y - py) / ry) ** 2 <= 1.0

    # The temple: a hollow behind the near eye.
    fill(ellipse(46.5, 37.0, 5.5, 8.0), "d")
    # Sockets: the far one narrow, tucked in at the face's edge; the near one full size.
    for ex, rx in ((11.5, 4.6), (28.5, 8.4)):
        fill(ellipse(ex, 38.5, rx + 1.2, 8.4), "o")
        fill(ellipse(ex, 38.0, rx, 7.2), "k")
        fill(lambda x, y, ex=ex, rx=rx: ellipse(ex, 38.0, rx, 7.2)(x, y) and y >= 42, "o")
        fill(lambda x, y, ex=ex, rx=rx: ellipse(ex, 39.0, rx + 2.0, 9.2)(x, y)
             and not ellipse(ex, 38.5, rx + 1.2, 8.4)(x, y) and y >= 44, "h")
    # The cheekbone, running back from under the near eye toward the ear.
    fill(lambda x, y: y == 48 and 32 <= x <= 47, "h")
    fill(lambda x, y: y == 49 and 34 <= x <= 47, "d")
    # Nose, on the face's centre line, between the eyes.
    fill(lambda x, y: 47 <= y <= 53 and -0.3 - (54 - y) * 0.28 <= x - 18.0 <= (54 - y) * 0.42 + 0.3,
         "k")
    # Teeth: a small patch of rounded bumps at the front, under the nose, as on the plastic
    # skull. Each is a lit pixel with a shadow below and to the right, and the columns close
    # up as the face turns away.
    teeth = ellipse(18.5, 60.5, 10.5, 5.0)
    fill(teeth, "R")
    for y in (58, 61, 64):
        for x in (9, 12, 15, 18, 21, 24, 26, 28):
            if teeth(x, y) and teeth(x + 1, y + 1):
                grid[y][x] = "h"
                grid[y + 1][x + 1] = "d"
                grid[y][x + 1] = "d"

    # Gloss on the dome.
    for (gx, gy) in [(14, 8), (15, 8), (13, 9), (14, 9), (12, 11), (13, 10), (11, 13),
                     (19, 5), (20, 5), (21, 4)]:
        grid[gy][gx] = "w"
    # The mint swirl on the lid, toward the back of the head.
    for i in range(36):
        a = math.radians(200 + i * 4.2)
        r = 9 + i * 0.22
        x = round(40 + r * math.cos(a))
        y = round(13 + r * 0.55 * math.sin(a))
        if 0 <= y < crack_row(x) - 2 and grid[y][x] != ".":
            grid[y][x] = "g"
            if y - 1 >= 0 and grid[y - 1][x] not in (".", "g"):
                grid[y - 1][x] = "G"

    # The crack: a dark line along the head's broken edge, and a shaded lip on the lid.
    for x in range(SKULL_W):
        r = crack_row(x)
        if grid[r][x] != ".":
            grid[r][x] = "o"
        if grid[r - 1][x] != ".":
            grid[r - 1][x] = "d"

    # Outline everything, so it reads on black.
    out = [row[:] for row in grid]
    for y in range(SKULL_H):
        for x in range(SKULL_W):
            if grid[y][x] != ".":
                continue
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < SKULL_W and 0 <= ny < SKULL_H and grid[ny][nx] != ".":
                    out[y][x] = "o"
                    break
    return out


def write_header(path, logo, skull):
    lw = len(logo[0])
    stride = (lw + 7) // 8
    lines = [
        "// Generated by host/tools/make_splash_art.py from assets/bay-mud-logo.jpg.",
        "// Don't edit by hand: change the script and run it again.",
        "#pragma once",
        "#include <cstdint>",
        "",
        "namespace ui {",
        "namespace splash_art {",
        "",
        f"constexpr int kLogoWidth = {lw};",
        f"constexpr int kLogoHeight = {len(logo)};",
        f"constexpr int kLogoStride = {stride};",
        "// One bit a pixel, most significant first.",
        "constexpr uint8_t kLogo[kLogoHeight][kLogoStride] = {",
    ]
    for row in logo:
        packed = []
        for b in range(stride):
            v = 0
            for bit in range(8):
                x = b * 8 + bit
                if x < lw and row[x]:
                    v |= 0x80 >> bit
            packed.append(v)
        lines.append("    {" + ", ".join(f"0x{v:02X}" for v in packed) + "},")
    lines += [
        "};",
        "",
        f"constexpr int kSkullWidth = {SKULL_W};",
        f"constexpr int kSkullHeight = {SKULL_H};",
        "// Per column, the first row of the head below the crack. Rows above are the lid.",
        "constexpr uint8_t kSkullCrack[kSkullWidth] = {"
        + ", ".join(str(crack_row(x)) for x in range(SKULL_W)) + "};",
        "// Two pixels a byte, high nibble first. 0 is transparent; see kSkullColors in splash.cpp.",
        "constexpr uint8_t kSkull[kSkullHeight][kSkullWidth / 2] = {",
    ]
    for row in skull:
        codes = [CODES[c] for c in row]
        packed = [(codes[i] << 4) | codes[i + 1] for i in range(0, SKULL_W, 2)]
        lines.append("    {" + ", ".join(f"0x{v:02X}" for v in packed) + "},")
    lines += ["};", "", "}  // namespace splash_art", "}  // namespace ui", ""]
    with open(path, "w") as f:
        f.write("\n".join(lines))


def write_preview(path, logo, skull):
    """The logo on the left and the skull on the right, facing it, at 4x."""
    scale = 4
    lw = len(logo[0])
    w = lw + 20 + SKULL_W
    h = max(SKULL_H, len(logo))
    img = Image.new("RGB", (w * scale, h * scale))
    px = img.load()

    def put(x, y, color):
        for sy in range(scale):
            for sx in range(scale):
                px[x * scale + sx, y * scale + sy] = color

    for y, row in enumerate(logo):
        for x, v in enumerate(row):
            if v:
                put(x, y, PREVIEW_RGB[7])
    for y, row in enumerate(skull):
        for x, c in enumerate(row):
            if c != ".":
                put(lw + 20 + x, y + h - SKULL_H, PREVIEW_RGB[CODES[c]])
    img.save(path)


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    logo = logo_bitmap(sys.argv[1])
    skull = skull_art()
    write_header(sys.argv[2], logo, skull)
    if len(sys.argv) > 3:
        write_preview(sys.argv[3], logo, skull)
    print(f"logo {len(logo[0])}x{len(logo)}, skull {SKULL_W}x{SKULL_H}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
