#!/usr/bin/env python3
"""Generates Workshop Cardputer's splash art header: the bottom of a Workshop Computer
panel, where the program card goes in, and the card itself, both as 4-bit pixel art.

    python3 -I tools/make_workshop_splash_art.py \\
        ../firmware/components/cards/assets/Standalone_computer_rev1.svg \\
        ../firmware/components/cards/assets/88-blank.svg \\
        ../firmware/components/cards/src/workshop_splash_art.h [preview.png]

Needs Pillow. The SVGs are Music Thing Modular's, from the Workshop_Computer repository
(firmware/components/cards/assets/README.md). Only the SVG these two files use is read:
rect, circle, polygon, polyline, line and path (M L H V C S Q Z), with translate and rotate.

Left out of the panel: the six LEDs, which splash.cpp draws so it can light them, and the
Workshop Computer wordmark, which splash.cpp replaces with the product name in its own
font. The preview, if asked for, shows the panel at 4x with the card above the slot and
the LEDs lit.
"""
import math
import re
import sys
import xml.etree.ElementTree as ET

from PIL import Image, ImageDraw

NS = "{http://www.w3.org/2000/svg}"

# The crop of the panel, in SVG units: from under the toggle switch to the bottom edge.
CROP_TOP = 298.0
CROP_BOTTOM = 364.25
PANEL_WIDTH = 114.28
SCALE = 1.6  # screen pixels per SVG unit
SCREEN_W = 240
SS = 4  # supersampling

CARD_W = 52  # pixels, a little narrower than the slot: the card goes in short end first

# Panel pixel codes, and the colours they're matched against. splash.cpp maps the codes to
# palette colours.
PANEL_CODES = [
    (0, (0x41, 0x40, 0x42)),  # panel
    (1, (0xD4, 0xAF, 0x37)),  # gold trace
    (2, (0x8B, 0x78, 0x3D)),  # gold, half covering a pixel
    (3, (0x20, 0x1E, 0x1E)),  # slot and button
    (4, (0x32, 0x30, 0x31)),  # screw head
    (5, (0x58, 0x59, 0x5B)),  # screw slot
    (6, (0xFF, 0xFF, 0xFF)),  # tick marks
]
# Card codes: 0 is transparent.
CARD_GREEN = (0x27, 0x74, 0x3A)
CARD_LABEL = (0xFD, 0xFD, 0xFD)

LED_COLOURS = {"#f80012", "#1d1d1b"}
LED_LIT = (0xF8, 0x00, 0x12)


# --- SVG reading -------------------------------------------------------------------------

NUMBER = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def mat_mul(a, b):
    """Affine matrices as (a, b, c, d, e, f), as SVG writes them."""
    return (a[0] * b[0] + a[2] * b[1], a[1] * b[0] + a[3] * b[1],
            a[0] * b[2] + a[2] * b[3], a[1] * b[2] + a[3] * b[3],
            a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5])


IDENTITY = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def parse_transform(text):
    m = IDENTITY
    for name, args in re.findall(r"(\w+)\s*\(([^)]*)\)", text or ""):
        v = [float(n) for n in NUMBER.findall(args)]
        if name == "translate":
            t = (1.0, 0.0, 0.0, 1.0, v[0], v[1] if len(v) > 1 else 0.0)
        elif name == "scale":
            t = (v[0], 0.0, 0.0, v[1] if len(v) > 1 else v[0], 0.0, 0.0)
        elif name == "rotate":
            r = math.radians(v[0])
            t = (math.cos(r), math.sin(r), -math.sin(r), math.cos(r), 0.0, 0.0)
            if len(v) == 3:
                t = mat_mul(mat_mul((1, 0, 0, 1, v[1], v[2]), t), (1, 0, 0, 1, -v[1], -v[2]))
        elif name == "matrix":
            t = tuple(v)
        else:
            raise ValueError("transform %s isn't handled" % name)
        m = mat_mul(m, t)
    return m


def apply(m, p):
    return (m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5])


def bezier(p0, p1, p2, p3, steps=16):
    out = []
    for i in range(1, steps + 1):
        t = i / steps
        u = 1 - t
        out.append((u ** 3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t ** 3 * p3[0],
                    u ** 3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t ** 3 * p3[1]))
    return out


def path_points(d):
    """A path's subpaths as lists of points, curves flattened."""
    tokens = re.findall(r"[A-Za-z]|" + NUMBER.pattern, d)
    subpaths, current = [], []
    pos = start = (0.0, 0.0)
    last_ctrl = None
    cmd = None
    i = 0

    def take(n):
        nonlocal i
        vals = [float(t) for t in tokens[i:i + n]]
        i += n
        return vals

    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
            if cmd in "Zz":
                if current:
                    current.append(start)
                    subpaths.append(current)
                current = []
                pos = start
                last_ctrl = None
                continue
        rel = cmd.islower()
        c = cmd.upper()
        ox, oy = pos if rel else (0.0, 0.0)
        if c == "M":
            x, y = take(2)
            if current:
                subpaths.append(current)
            pos = start = (ox + x, oy + y)
            current = [pos]
            cmd = "l" if rel else "L"  # more pairs after a move are lines
            last_ctrl = None
        elif c == "L":
            x, y = take(2)
            pos = (ox + x, oy + y)
            current.append(pos)
            last_ctrl = None
        elif c == "H":
            (x,) = take(1)
            pos = (ox + x if rel else x, pos[1])
            current.append(pos)
            last_ctrl = None
        elif c == "V":
            (y,) = take(1)
            pos = (pos[0], oy + y if rel else y)
            current.append(pos)
            last_ctrl = None
        elif c == "C":
            x1, y1, x2, y2, x, y = take(6)
            p1, p2, p3 = (ox + x1, oy + y1), (ox + x2, oy + y2), (ox + x, oy + y)
            current.extend(bezier(pos, p1, p2, p3))
            pos, last_ctrl = p3, p2
        elif c == "S":
            x2, y2, x, y = take(4)
            p1 = (2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]) if last_ctrl else pos
            p2, p3 = (ox + x2, oy + y2), (ox + x, oy + y)
            current.extend(bezier(pos, p1, p2, p3))
            pos, last_ctrl = p3, p2
        elif c == "Q":
            x1, y1, x, y = take(4)
            q, p3 = (ox + x1, oy + y1), (ox + x, oy + y)
            p1 = (pos[0] + 2 / 3 * (q[0] - pos[0]), pos[1] + 2 / 3 * (q[1] - pos[1]))
            p2 = (p3[0] + 2 / 3 * (q[0] - p3[0]), p3[1] + 2 / 3 * (q[1] - p3[1]))
            current.extend(bezier(pos, p1, p2, p3))
            pos, last_ctrl = p3, None
        else:
            raise ValueError("path command %s isn't handled" % cmd)
    if current:
        subpaths.append(current)
    return subpaths


def colour(text):
    if not text or text == "none":
        return None
    text = text.strip()
    if text == "gray":
        return (0x80, 0x80, 0x80)
    if text.startswith("#"):
        h = text[1:]
        if len(h) == 3:
            h = "".join(ch * 2 for ch in h)
        return tuple(int(h[k:k + 2], 16) for k in (0, 2, 4))
    raise ValueError("colour %s isn't handled" % text)


def shapes(root):
    """Every drawable element as (kind, element, matrix, group ids), in paint order."""
    out = []

    def walk(e, m, groups):
        tag = e.tag.replace(NS, "")
        m = mat_mul(m, parse_transform(e.get("transform")))
        if tag in ("svg", "g"):
            for child in e:
                walk(child, m, groups + [e.get("id") or ""])
        elif tag in ("rect", "circle", "polygon", "polyline", "line", "path"):
            out.append((tag, e, m, groups))

    walk(root, IDENTITY, [])
    return out


def outline(tag, e, m):
    """The element's subpaths in user space, and whether they're closed."""
    f = lambda n: float(e.get(n, 0))
    if tag == "rect":
        x, y, w, h = f("x"), f("y"), f("width"), f("height")
        pts = [(x, y), (x + w, y), (x + w, y + h), (x, y + h), (x, y)]
        return [[apply(m, p) for p in pts]], True
    if tag == "circle":
        cx, cy, r = f("cx"), f("cy"), f("r")
        pts = [(cx + r * math.cos(a * math.pi / 32), cy + r * math.sin(a * math.pi / 32))
               for a in range(65)]
        return [[apply(m, p) for p in pts]], True
    if tag in ("polygon", "polyline"):
        v = [float(n) for n in NUMBER.findall(e.get("points"))]
        pts = list(zip(v[0::2], v[1::2]))
        if tag == "polygon":
            pts.append(pts[0])
        return [[apply(m, p) for p in pts]], tag == "polygon"
    if tag == "line":
        return [[apply(m, (f("x1"), f("y1"))), apply(m, (f("x2"), f("y2")))]], False
    subs = path_points(e.get("d"))
    return [[apply(m, p) for p in sub] for sub in subs], True


def stroke_scale(m):
    return math.sqrt(abs(m[0] * m[3] - m[1] * m[2]))


# --- The panel ---------------------------------------------------------------------------


def is_led(tag, e):
    return (tag == "circle" and e.get("fill") in LED_COLOURS and float(e.get("cy")) > CROP_TOP
            and float(e.get("r")) < 5.0)  # the button beside the slot is the same black


def is_wordmark(tag, e, m, groups):
    if tag != "path" or "White-standalone" not in groups or e.get("fill") != "#fff":
        return False
    subs, _ = outline(tag, e, m)
    return min(p[1] for sub in subs for p in sub) > 341.0


def render_panel(root):
    k = SCALE * SS
    w = round(PANEL_WIDTH * SCALE)
    h = round((CROP_BOTTOM - CROP_TOP) * SCALE)
    img = Image.new("RGB", (w * SS, h * SS), PANEL_CODES[0][1])
    draw = ImageDraw.Draw(img)
    to_px = lambda p: (p[0] * k, (p[1] - CROP_TOP) * k)
    leds = []
    for tag, e, m, groups in shapes(root):
        if is_led(tag, e):
            leds.append((float(e.get("cx")), float(e.get("cy")), float(e.get("r")),
                         e.get("fill") == "#f80012"))
            continue
        if is_wordmark(tag, e, m, groups):
            continue
        subs, closed = outline(tag, e, m)
        fill = colour(e.get("fill", "#000"))
        stroke = colour(e.get("stroke"))
        if fill and closed:
            for sub in subs:
                draw.polygon([to_px(p) for p in sub], fill=fill)
        if stroke:
            width = float(e.get("stroke-width", 1)) * stroke_scale(m) * k
            # Hairlines still show as a pixel.
            width = max(SS, round(width))
            for sub in subs:
                draw.line([to_px(p) for p in sub], fill=stroke, width=width, joint="curve")
    small = img.resize((w, h), Image.BOX)
    codes = []
    for y in range(h):
        row = []
        for x in range(w):
            px = small.getpixel((x, y))
            row.append(min(PANEL_CODES, key=lambda c: sum((a - b) ** 2 for a, b in zip(px, c[1])))[0])
        codes.append(row)
    return codes, leds


# --- The card ----------------------------------------------------------------------------


def render_card(root):
    """The card as drawn in the SVG is on its side, with the label hole top left and the
    notched edge along the bottom. Turned upright and flipped over, which is transposing
    it, the hole stays top left, the notch runs down the right, and the short end without
    the hole goes into the slot first. The SVG draws the hole white; here it's see-through,
    so the panel shows through it."""
    vb = [float(n) for n in NUMBER.findall(root.get("viewBox"))]
    # On its side, its height becomes the upright card's width.
    side_h = CARD_W
    side_w = round(vb[2] * CARD_W / vb[3])
    k = side_h * SS / vb[3]
    img = Image.new("RGBA", (side_w * SS, side_h * SS), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    for tag, e, m, _ in shapes(root):
        subs, closed = outline(tag, e, m)
        fill = colour(e.get("fill", "#000"))
        for sub in subs:
            draw.polygon([((p[0] - vb[0]) * k, (p[1] - vb[1]) * k) for p in sub],
                         fill=fill + (255,))
    small = img.resize((side_w, side_h), Image.BOX).transpose(Image.Transpose.TRANSPOSE)
    codes = []
    for y in range(small.height):
        row = []
        for x in range(small.width):
            r, g, b, a = small.getpixel((x, y))
            # The label hole is drawn white in the SVG; here it's a hole, so how much of
            # the pixel is card is the alpha less however white it is.
            white = min(1.0, max(0.0, (r - CARD_GREEN[0]) / (CARD_LABEL[0] - CARD_GREEN[0])))
            cover = a / 255 * (1.0 - white)
            if cover < 0.375:
                row.append(0)
            elif cover < 0.78:
                row.append(3)  # the edge, half covered
            else:
                row.append(1)  # green
        codes.append(row)
    return codes


# --- Output ------------------------------------------------------------------------------


def packed(codes):
    rows = []
    for row in codes:
        padded = row + [0] * (len(row) % 2)
        rows.append([padded[i] << 4 | padded[i + 1] for i in range(0, len(padded), 2)])
    return rows


def c_rows(rows, indent="    "):
    return "\n".join(indent + "{" + ", ".join("0x%02X" % v for v in r) + "}," for r in rows)


def main():
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    panel_svg, card_svg, out_path = sys.argv[1:4]
    panel, leds = render_panel(ET.parse(panel_svg).getroot())
    card = render_card(ET.parse(card_svg).getroot())
    pw, ph = len(panel[0]), len(panel)
    cw, ch = len(card[0]), len(card)
    art_x = (SCREEN_W - pw) // 2

    # In screen pixels.
    sx = lambda u: art_x + round(u * SCALE)
    sy = lambda u: round((u - CROP_TOP) * SCALE)
    # The panel's slot, from the SVG.
    slot = (47.5034, 327.8139, 36.4521, 6.6872)
    slot_px = (sx(slot[0]), sy(slot[1]), round(slot[2] * SCALE), round(slot[3] * SCALE))
    leds = sorted(leds, key=lambda l: (round(l[1]), l[0]))
    led_r = round(leds[0][2] * SCALE)

    with open(out_path, "w") as out:
        out.write("// Generated by host/tools/make_workshop_splash_art.py from\n")
        out.write("// assets/Standalone_computer_rev1.svg and assets/88-blank.svg.\n")
        out.write("// Don't edit by hand: change the script and run it again.\n")
        out.write("#pragma once\n#include <cstdint>\n\nnamespace cards {\nnamespace splash_art {\n\n")
        out.write("// The bottom of the panel, at the top of the screen and centred.\n")
        out.write("constexpr int kPanelX = %d;\nconstexpr int kPanelY = 0;\n" % art_x)
        out.write("constexpr int kPanelWidth = %d;\nconstexpr int kPanelHeight = %d;\n" % (pw, ph))
        out.write("constexpr int kPanelStride = %d;\n" % ((pw + 1) // 2))
        out.write("// Two pixels a byte, the left one high. Codes: 0 panel, 1 gold, 2 gold half\n")
        out.write("// covering a pixel, 3 slot and button, 4 screw, 5 screw slot, 6 tick marks.\n")
        out.write("constexpr uint8_t kPanel[kPanelHeight][kPanelStride] = {\n")
        out.write(c_rows(packed(panel)) + "\n};\n\n")
        out.write("// The card slot, in screen pixels.\n")
        out.write("constexpr int kSlotX = %d;\nconstexpr int kSlotY = %d;\n" % slot_px[:2])
        out.write("constexpr int kSlotWidth = %d;\nconstexpr int kSlotHeight = %d;\n\n" % slot_px[2:])
        out.write("// Where the wordmark is on the panel: under the tick marks, from the slot's left.\n")
        out.write("constexpr int kNameX = %d;\nconstexpr int kNameY = %d;\n\n" % (sx(48.6), sy(342.3)))
        out.write("// The LEDs, top row first, in screen pixels; and which the panel shows lit.\n")
        out.write("constexpr int kLedCount = %d;\nconstexpr int kLedRadius = %d;\n" % (len(leds), led_r))
        out.write("constexpr int kLedX[kLedCount] = {%s};\n" % ", ".join(str(sx(l[0])) for l in leds))
        out.write("constexpr int kLedY[kLedCount] = {%s};\n" % ", ".join(str(sy(l[1])) for l in leds))
        out.write("constexpr bool kLedLit[kLedCount] = {%s};\n\n" %
                  ", ".join("true" if l[3] else "false" for l in leds))
        out.write("// The program card, upright: label hole top left, short end without it at the bottom.\n")
        out.write("constexpr int kCardWidth = %d;\nconstexpr int kCardHeight = %d;\n" % (cw, ch))
        out.write("constexpr int kCardStride = %d;\n" % ((cw + 1) // 2))
        out.write("// Codes: 0 clear, label hole included, 1 green, 3 the edge, half covering a pixel.\n")
        out.write("constexpr uint8_t kCard[kCardHeight][kCardStride] = {\n")
        out.write(c_rows(packed(card)) + "\n};\n\n")
        out.write("}  // namespace splash_art\n}  // namespace cards\n")

    if len(sys.argv) == 5:
        rgb = dict(PANEL_CODES)
        img = Image.new("RGB", (SCREEN_W, ph + 4), (0, 0, 0))
        for y in range(ph):
            for x in range(pw):
                img.putpixel((art_x + x, y), rgb[panel[y][x]])
        draw = ImageDraw.Draw(img)
        for l in leds:
            cx, cy = sx(l[0]), sy(l[1])
            draw.ellipse((cx - led_r, cy - led_r, cx + led_r, cy + led_r),
                         fill=LED_LIT if l[3] else (0x1D, 0x1D, 0x1B))
        card_rgb = {1: CARD_GREEN, 3: (0x1B, 0x52, 0x29)}
        left = slot_px[0] + (slot_px[2] - cw) // 2
        top = slot_px[1] + slot_px[3] // 2 - 24
        for y in range(ch):
            if top + y >= slot_px[1] + slot_px[3] // 2:
                break  # in the slot
            for x in range(cw):
                if card[y][x]:
                    img.putpixel((left + x, top + y), card_rgb[card[y][x]])
        img.resize((img.width * 4, img.height * 4), Image.NEAREST).save(sys.argv[4])


if __name__ == "__main__":
    main()
