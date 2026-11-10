#!/usr/bin/env python3
"""Builds docs/manual.pdf: the user manual, in the splash screen's look.

Pages are black like the splash, headings are set in the device's own 5x7 pixel font
(turned into a TrueType font from firmware/components/ui/src/font5x7.h), and the
screenshots are drawn by the same UI code as the board, through tools/ui_render.

Needs reportlab, fonttools and Pillow. Run from host/:

    python3 tools/make_manual.py
"""
import collections
import pathlib
import re
import subprocess
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from PIL import Image
from reportlab.lib import colors
from reportlab.lib.enums import TA_CENTER
from reportlab.lib.pagesizes import A5
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import mm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.pdfmetrics import registerFontFamily
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (BaseDocTemplate, CondPageBreak, Flowable, Frame, Image as RLImage,
                                KeepTogether, NextPageTemplate, PageBreak, PageTemplate,
                                Paragraph, Spacer, Table, TableStyle)
from reportlab.platypus.tableofcontents import TableOfContents

HOST = pathlib.Path(__file__).resolve().parent.parent
ROOT = HOST.parent
OUT = HOST / "out" / "manual"
PDF = ROOT / "docs" / "manual.pdf"

# ---- The device palette, from firmware/components/ui/src/theme.cpp ----
BLACK = colors.HexColor("#000000")
BG = colors.HexColor("#0C0E13")
PANEL = colors.HexColor("#1B1F29")
PANEL_HI = colors.HexColor("#2C3242")
LINE = colors.HexColor("#3C4458")
TEXT = colors.HexColor("#ECE8DF")
TEXT_DIM = colors.HexColor("#8E93A2")
ACCENT = colors.HexColor("#FFB020")
GOOD = colors.HexColor("#52D17F")
WARN = colors.HexColor("#FFD03A")
BAD = colors.HexColor("#FF5A55")
INFO = colors.HexColor("#58C4F2")
SKULL = colors.HexColor("#D91F1A")
MINT = colors.HexColor("#00FFC8")
MINT_LIGHT = colors.HexColor("#C8FFF0")


# ---- The pixel font ----

def build_pixel_font(path):
    """A TrueType font from the board's 5x7 font: each lit pixel is a square."""
    header = (ROOT / "firmware/components/ui/src/font5x7.h").read_text()
    rows = re.findall(r"\{(0x[0-9A-Fa-f]{2}(?:,\s*0x[0-9A-Fa-f]{2}){4})\}", header)
    assert len(rows) == 95, len(rows)
    px = 125  # 8 pixels to the em
    order = [".notdef"] + [f"uni{c:04X}" for c in range(0x20, 0x7F)]
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    for i, row in enumerate(rows):
        columns = [int(v, 16) for v in row.split(",")]
        pen = TTGlyphPen(None)
        for x, bits in enumerate(columns):
            y = 0
            while y < 7:
                if not (bits >> y) & 1:
                    y += 1
                    continue
                start = y
                while y < 7 and (bits >> y) & 1:
                    y += 1
                # Row 0 is the top; the baseline is under row 6.
                bottom, top = (7 - y) * px, (7 - start) * px
                left, right = x * px, (x + 1) * px
                pen.moveTo((left, bottom))
                pen.lineTo((left, top))
                pen.lineTo((right, top))
                pen.lineTo((right, bottom))
                pen.closePath()
        glyphs[f"uni{0x20 + i:04X}"] = pen.glyph()
    fb = FontBuilder(1000, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({c: f"uni{c:04X}" for c in range(0x20, 0x7F)})
    fb.setupGlyf(glyphs)
    glyf = fb.font["glyf"]
    metrics = {}
    for name in order:
        g = glyf[name]
        g.recalcBounds(glyf)
        metrics[name] = (6 * px, getattr(g, "xMin", 0))
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=8 * px, descent=-px)
    fb.setupNameTable({"familyName": "Bay Mud Pixel", "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=8 * px, sTypoDescender=-px, usWinAscent=8 * px, usWinDescent=px)
    fb.setupPost()
    fb.save(str(path))


# ---- Screens ----

def render_screens():
    subprocess.run(["make", "build/ui_render"], cwd=HOST, check=True,
                   stdout=subprocess.DEVNULL)
    shots = OUT / "screens"
    shots.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(HOST / "build/ui_render"), str(shots), "4"], cwd=HOST, check=True,
                   stdout=subprocess.DEVNULL)
    # The splash art without its status lines, and the skull on its own.
    splash = Image.open(shots / "splash_waiting.png")
    splash.crop((0, 0, 960, 440)).save(OUT / "cover.png")
    splash.crop((600, 60, 900, 440)).save(OUT / "skull.png")
    return shots


# ---- Styles ----

def styles():
    s = {}
    s["body"] = ParagraphStyle("body", fontName="Helvetica", fontSize=8.6, leading=12.4,
                               textColor=TEXT, spaceAfter=5)
    s["dim"] = ParagraphStyle("dim", parent=s["body"], textColor=TEXT_DIM, fontSize=7.8,
                              leading=11)
    s["h1"] = ParagraphStyle("H1", fontName="Pixel", fontSize=20, leading=24, textColor=MINT,
                             spaceAfter=4)
    s["title"] = ParagraphStyle("title", parent=s["h1"])
    s["h2"] = ParagraphStyle("H2", fontName="Pixel", fontSize=10, leading=14, textColor=ACCENT,
                             spaceBefore=8, spaceAfter=4)
    s["lede"] = ParagraphStyle("lede", parent=s["body"], fontSize=9.6, leading=14,
                               textColor=MINT_LIGHT, spaceAfter=8)
    s["cell"] = ParagraphStyle("cell", parent=s["body"], fontSize=7.8, leading=10.4,
                               spaceAfter=0)
    s["head"] = ParagraphStyle("head", fontName="Pixel", fontSize=7, leading=10,
                               textColor=MINT)
    s["caption"] = ParagraphStyle("caption", fontName="Pixel", fontSize=6, leading=9,
                                  textColor=TEXT_DIM, alignment=TA_CENTER)
    s["code"] = ParagraphStyle("code", fontName="Courier", fontSize=6.2, leading=9,
                               textColor=MINT_LIGHT)
    s["bullet"] = ParagraphStyle("bullet", parent=s["body"], leftIndent=10, bulletIndent=1,
                                 spaceAfter=2.5)
    return s


ST = None
SECTION = {"code": "", "title": ""}


def markup(text):
    """<k>Fn+x</k> marks a key; set in the pixel font, in amber."""
    text = re.sub(r"<k>(.*?)</k>", r'<font name="Pixel" size="7.4" color="#FFB020">\1</font>', text)
    text = re.sub(r"<m>(.*?)</m>", r'<font name="Pixel" size="7.4" color="#00FFC8">\1</font>', text)
    return text


def P(text, style="body"):
    return Paragraph(markup(text), ST[style])


def bullets(items):
    return [Paragraph(markup(t), ST["bullet"], bulletText="•") for t in items]


class Mark(Flowable):
    """Sets the header's section when it's drawn."""

    def __init__(self, code, title):
        super().__init__()
        self.code, self.title = code, title
        self.width = self.height = 0

    def draw(self):
        SECTION["code"], SECTION["title"] = self.code, self.title


class Rule(Flowable):
    def __init__(self, color=SKULL, thickness=1.2, space=6):
        super().__init__()
        self.color, self.thickness, self.space = color, thickness, space

    def wrap(self, w, h):
        self.width = w
        return w, self.space

    def draw(self):
        self.canv.setStrokeColor(self.color)
        self.canv.setLineWidth(self.thickness)
        self.canv.line(0, self.space / 2, self.width, self.space / 2)


def chapter(code, title, lede=None):
    out = [PageBreak(), Mark(code, title), P(title, "h1"), Rule()]
    if lede:
        out.append(P(lede, "lede"))
    return out


def h2(text):
    # Enough room for a heading and a row of screens, so a heading never ends a page.
    return CondPageBreak(130), P(text, "h2")


def table(rows, widths, header=True):
    data = []
    for r, row in enumerate(rows):
        style = "head" if header and r == 0 else "cell"
        data.append([P(c, style) if isinstance(c, str) else c for c in row])
    t = Table(data, colWidths=widths, repeatRows=1 if header else 0, hAlign="LEFT")
    cmds = [
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
        ("LEFTPADDING", (0, 0), (-1, -1), 4),
        ("RIGHTPADDING", (0, 0), (-1, -1), 4),
        ("TOPPADDING", (0, 0), (-1, -1), 2.6),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 2.6),
        ("LINEBELOW", (0, 0), (-1, -1), 0.4, LINE),
    ]
    start = 0
    if header:
        cmds.append(("BACKGROUND", (0, 0), (-1, 0), PANEL_HI))
        start = 1
    for r in range(start, len(rows)):
        cmds.append(("BACKGROUND", (0, r), (-1, r), PANEL if (r - start) % 2 == 0 else BG))
    t.setStyle(TableStyle(cmds))
    if len(rows) <= 24:
        return [KeepTogether([t]), Spacer(1, 7)]
    return [t, Spacer(1, 7)]


def code(text):
    lines = text.strip("\n").split("\n")
    body = "<br/>".join(l.replace("&", "&amp;").replace("<", "&lt;").replace(" ", "&nbsp;")
                        for l in lines)
    t = Table([[Paragraph(body, ST["code"])]], colWidths=[CONTENT_W], hAlign="LEFT")
    t.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, -1), PANEL),
        ("LINEBEFORE", (0, 0), (0, -1), 2, MINT),
        ("LEFTPADDING", (0, 0), (-1, -1), 8),
        ("TOPPADDING", (0, 0), (-1, -1), 5),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 6),
    ]))
    return [t, Spacer(1, 7)]


def screen(name, caption, width):
    path = SHOTS / f"{name}.png"
    img = RLImage(str(path), width=width, height=width * 135 / 240)
    t = Table([[img], [Paragraph(caption, ST["caption"])]], colWidths=[width + 4])
    t.setStyle(TableStyle([
        ("BOX", (0, 0), (0, 0), 1.2, LINE),
        ("LEFTPADDING", (0, 0), (-1, -1), 2),
        ("RIGHTPADDING", (0, 0), (-1, -1), 2),
        ("TOPPADDING", (0, 0), (0, 0), 2),
        ("BOTTOMPADDING", (0, 0), (0, 0), 2),
        ("TOPPADDING", (0, 1), (0, 1), 3),
        ("BOTTOMPADDING", (0, 1), (0, 1), 0),
        ("ALIGN", (0, 0), (-1, -1), "CENTER"),
    ]))
    return t


def screens(pairs, cols=2):
    gap = 8
    width = (CONTENT_W - gap * (cols - 1)) / cols - 4
    cells = [screen(n, c, width) for n, c in pairs]
    rows = [cells[i:i + cols] for i in range(0, len(cells), cols)]
    if len(rows[-1]) < cols:
        rows[-1] += [""] * (cols - len(rows[-1]))
    t = Table(rows, colWidths=[width + 4 + gap] * cols, hAlign="LEFT")
    t.setStyle(TableStyle([
        ("LEFTPADDING", (0, 0), (-1, -1), 0),
        ("RIGHTPADDING", (0, 0), (-1, -1), gap),
        ("TOPPADDING", (0, 0), (-1, -1), 0),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 8),
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
    ]))
    return [t]


def big_screen(name, caption):
    return [screen(name, caption, CONTENT_W - 4), Spacer(1, 8)]


# ---- Page furniture ----

PAGE_W, PAGE_H = A5
MARGIN = 13 * mm
HEADER_H = 20
CONTENT_W = PAGE_W - 2 * MARGIN


def paint_background(canvas, doc):
    canvas.saveState()
    canvas.setFillColor(BLACK)
    canvas.rect(0, 0, PAGE_W, PAGE_H, stroke=0, fill=1)
    canvas.restoreState()


def paint_header(canvas, doc):
    canvas.saveState()
    top = PAGE_H - HEADER_H
    canvas.setFillColor(PANEL)
    canvas.rect(0, top, PAGE_W, HEADER_H, stroke=0, fill=1)
    canvas.setStrokeColor(LINE)
    canvas.setLineWidth(1)
    canvas.line(0, top, PAGE_W, top)
    # The mode pill, like the board's header.
    code_text = SECTION["code"] or "BAY MUD"
    canvas.setFont("Pixel", 8)
    pill_w = pdfmetrics.stringWidth(code_text, "Pixel", 8) + 10
    canvas.setFillColor(ACCENT)
    canvas.rect(MARGIN, top + 4, pill_w, HEADER_H - 8, stroke=0, fill=1)
    canvas.setFillColor(BLACK)
    canvas.drawString(MARGIN + 5, top + 7.2, code_text)
    canvas.setFillColor(TEXT)
    canvas.drawString(MARGIN + pill_w + 7, top + 7.2, SECTION["title"])
    canvas.setFillColor(TEXT_DIM)
    canvas.drawRightString(PAGE_W - MARGIN, top + 7.2, str(doc.page))
    # A red rule along the bottom, like the skull's.
    canvas.setStrokeColor(SKULL)
    canvas.setLineWidth(1.5)
    canvas.line(MARGIN, 9 * mm, PAGE_W - MARGIN, 9 * mm)
    canvas.setFont("Pixel", 6)
    canvas.setFillColor(TEXT_DIM)
    canvas.drawString(MARGIN, 5.5 * mm, "BAY MUD CARDPUTER")
    canvas.setFillColor(MINT)
    canvas.drawRightString(PAGE_W - MARGIN, 5.5 * mm, "MANUAL")
    canvas.restoreState()


class Manual(BaseDocTemplate):
    def __init__(self, path, **kw):
        super().__init__(str(path), pagesize=A5, leftMargin=MARGIN, rightMargin=MARGIN,
                         topMargin=HEADER_H + 14, bottomMargin=13 * mm, **kw)
        body = Frame(MARGIN, 13 * mm, CONTENT_W, PAGE_H - HEADER_H - 14 - 13 * mm, id="body",
                     leftPadding=0, rightPadding=0, topPadding=0, bottomPadding=0)
        cover = Frame(0, 0, PAGE_W, PAGE_H, id="cover", leftPadding=0, rightPadding=0,
                      topPadding=0, bottomPadding=0)
        self.addPageTemplates([
            PageTemplate("cover", [cover], onPage=paint_background),
            PageTemplate("page", [body], onPage=paint_background, onPageEnd=paint_header),
        ])

    def afterFlowable(self, flowable):
        if isinstance(flowable, Paragraph) and flowable.style.name == "H1":
            self.notify("TOCEntry", (0, flowable.getPlainText(), self.page))


class Cover(Flowable):
    def __init__(self, version):
        super().__init__()
        self.version = version

    def wrap(self, w, h):
        return PAGE_W, PAGE_H - 1

    def draw(self):
        c = self.canv
        art_w = PAGE_W - 24
        art_h = art_w * 440 / 960
        c.drawImage(str(OUT / "cover.png"), 12, PAGE_H - 70 - art_h, art_w, art_h)
        c.setFillColor(MINT)
        c.setFont("Pixel", 30)
        c.drawCentredString(PAGE_W / 2, PAGE_H - 120 - art_h, "MANUAL")
        c.setFillColor(TEXT_DIM)
        c.setFont("Pixel", 9)
        c.drawCentredString(PAGE_W / 2, PAGE_H - 140 - art_h,
                            "Firmware for the M5Stack Cardputer-ADV")
        c.setFillColor(TEXT)
        c.setFont("Pixel", 8)
        y = PAGE_H - 190 - art_h
        for mode, line in (("Guitar Synth", "six voices from a MIDI guitar"),
                           ("Sequencer", "8 tracks, arps and MIDI effects"),
                           ("LFO", "16 LFOs and envelopes on CCs")):
            c.setFillColor(ACCENT)
            c.drawRightString(PAGE_W / 2 - 6, y, mode)
            c.setFillColor(TEXT_DIM)
            c.drawString(PAGE_W / 2 + 6, y, line)
            y -= 15
        c.setFillColor(MINT)
        c.setFont("Pixel", 9)
        c.drawCentredString(PAGE_W / 2, 52, "Press any key")
        c.setFillColor(TEXT_DIM)
        c.setFont("Pixel", 6)
        c.drawCentredString(PAGE_W / 2, 30, self.version)


# ---- Content ----

def device_rows():
    kinds = {
        "Hologram Microcosm": "Pedal", "Chase Bliss Onward": "Pedal",
        "Chase Bliss Lost and Found": "Pedal", "Chase Bliss Brothers": "Pedal",
        "Chase Bliss Brothers 82": "Pedal", "Chase Bliss Bad Mood": "Pedal",
        "Synthstrom Deluge": "Groovebox", "Novation Circuit Rhythm": "Groovebox",
        "Woovebox": "Groovebox",
    }
    rows = [["Device", "Kind", "Setups", "Channel"]]
    for csv in sorted((ROOT / "midi/devices").glob("*.csv"), key=lambda p: p.stem.lower()):
        setups = ROOT / "midi/setups" / f"{csv.stem}.txt"
        text = setups.read_text() if setups.exists() else ""
        count = len(re.findall(r"^setup\s*=", text, re.M))
        channel = re.search(r"^channel\s*=\s*(\d+)", text, re.M)
        name = csv.stem.replace("Tooro", "T&ouml;&ouml;r&ouml;").replace("Brothers 82", "Brothers '82")
        rows.append([name, kinds.get(csv.stem, "Synth"), str(count),
                     channel.group(1) if channel else "slot's"])
    return rows


def story(version):
    s = [NextPageTemplate("page"), Cover(version), NextPageTemplate("page")]

    # ---- Contents
    toc = TableOfContents()
    toc.levelStyles = [ParagraphStyle("toc", fontName="Pixel", fontSize=9, leading=17,
                                      textColor=TEXT)]
    toc.dotsMinLevel = 0
    s += [PageBreak(), Mark("CONTENTS", ""), P("Contents", "title"), Rule(), Spacer(1, 6), toc]

    # ---- Starting
    s += chapter("START", "Getting started",
                 "Bay Mud turns the Cardputer into one of three instruments. It runs one mode at "
                 "a time and starts in the one you used last.")
    s += table([
        ["Mode", "What it's for"],
        ["<m>Guitar Synth</m>", "A six-voice synth played from a Fishman TriplePlay or any MIDI "
         "controller, one voice per string, with presets, macros, effects and MIDI learn."],
        ["<m>Sequencer</m>", "An 8-track MIDI sequencer with arps, MIDI effects, step entry and "
         "live recording, playing the internal synth or your own gear."],
        ["<m>LFO</m>", "16 LFOs and envelopes sent to CCs on external gear, free-running or "
         "following MIDI clock, with presets for real devices."],
    ], [62, CONTENT_W - 62])
    s += h2("Power on")
    s += [P("Slide the side switch on. The Bay Mud splash shows while the board starts.")]
    s += screens([("splash_waiting", "The splash, waiting for a key"),
                  ("splash_waiting_errors", "A problem at start-up is listed under it")])
    s += [P("When <m>Press any key</m> shows, any key opens the mode. That key does nothing else, "
            "so it can't change a setting by accident. The engines are already running, so MIDI "
            "plays while the splash is up. The System page can turn off the wait and the "
            "startup sound.")]
    s += h2("Changing mode")
    s += [P("<k>Fn+`</k> opens the mode menu on any page. Picking a mode restarts the board into "
            "it, so only that mode's engines use memory.")]
    s += screens([("mode_menu", "The mode menu"), ("mode_menu_confirm", "Switching asks first")])
    s += [P("<b>Hold <k>`</k> while powering on</b>, during the first couple of seconds, to start "
            "as a USB device and open the mode menu. The USB role is remembered across power-off, "
            "so this is the way back to a computer from host mode.")]

    # ---- Keys
    s += chapter("KEYS", "Keys and the screen",
                 "Every mode uses the same keys to move around, so once you know one page you know "
                 "them all.")
    s += table([
        ["Key", "What it does"],
        ["<k>;  .  ,  /</k>", "Up, down, left, right. On a page where letters play notes, hold "
         "<k>Fn</k> with them"],
        ["<k>-  =</k>", "Change the selected value. Hold <k>Shift</k> or <k>Fn</k> for bigger "
         "steps"],
        ["<k>Enter</k>", "Open, toggle or confirm"],
        ["<k>`</k> or <k>Del</k>", "Back"],
        ["<k>Tab</k>, <k>Shift+Tab</k>", "Next or previous page"],
        ["<k>Fn+1</k> to <k>Fn+9</k>", "Go straight to a page"],
        ["<k>Fn+`</k>", "Mode menu"],
        ["<k>Fn+x</k>", "Panic: all notes off, on any screen"],
        ["<k>Fn+b</k>", "Restart into the flasher, after a confirm"],
    ], [70, CONTENT_W - 70])
    s += [P("Questions start on <b>No</b>, so a stray <k>Enter</k> does nothing. Left and right "
            "switch to Yes, or press <k>y</k>. Short messages, like the panic note, pop up at the "
            "bottom for a moment.")]
    s += screens([("flasher_confirm", "A question starts on No"),
                  ("panic_toast", "Fn+x silences everything")])
    s += h2("The header")
    s += [P("Every page has the same strip along the top: the mode on the left, the page's name, a "
            "dot for each page, the USB state, and the battery at the right edge. <m>USB</m> turns "
            "green when a computer has connected, and in host mode <m>HOST</m> turns green once a "
            "MIDI device answers.")]
    s += table([
        ["Battery icon", "Means"],
        ["Fill and a number", "On battery. Green, amber below 40%, red below 15%"],
        ["Yellow lightning bolt", "Charging: plugged in with the side switch on"],
        ["Blue plug", "On USB with the side switch off. The battery is cut off and isn't charging"],
    ], [86, CONTENT_W - 86])
    s += [P("The board has no charge-status line, so it works the state out from the battery's "
            "voltage. A charger already plugged in at power-on isn't noticed until it's replugged, "
            "and the bolt stays on after the battery is full, until you unplug.", "dim")]

    # ---- Guitar Synth
    s += chapter("SYNTH", "Guitar Synth",
                 "Six voices, one per string, played from a MIDI guitar or any controller over "
                 "USB or DIN.")
    s += big_screen("synth_perform", "Perform: the preset, and a meter for each string")
    s += table([
        ["Page", "What's on it"],
        ["<m>1 Perform</m>", "The preset, each string's note and bend, voices and CPU. Left and "
         "right, or <k>-</k> and <k>=</k>, change preset. <k>Enter</k> opens the preset list"],
        ["<m>2 Sound</m>", "Macros and effects, and saving the sound as a user preset"],
        ["<m>3 Guitar</m>", "Pickup mode, first channel, string order, bend range, velocity gate "
         "and hold-off"],
        ["<m>4 MIDI learn</m>", "Program change on or off, and a CC for each macro"],
        ["<m>5 Monitor</m>", "Incoming MIDI, newest first, and the last note on each channel"],
        ["<m>6 Keys</m>", "Play the synth from the keyboard, <k>a</k> as C. <k>-</k> and "
         "<k>=</k> change octave"],
        ["<m>7 System</m>", "Settings shared by every mode"],
    ], [66, CONTENT_W - 66])
    s += h2("Presets")
    names = ["Tidal Strings", "Slow Whale", "Solina Dust", "Glass Fog", "Mud Bloom", "Tine EP",
             "Bell Tine", "Wurly Bark", "Clean Keys", "Round Bass", "Glide Lead", "Acid Rail",
             "Fat Unison", "Six Synths", "String Tower", "Orbit Choir"]
    grid = [[f'<font name="Pixel" color="#8E93A2">F{i * 4 + j + 1:02d}</font> {names[i * 4 + j]}'
             for j in range(4)] for i in range(4)]
    s += table(grid, [CONTENT_W / 4] * 4, header=False)
    s += [P("16 factory presets, <m>F01</m> to <m>F16</m>, and 16 user slots, <m>U01</m> to "
            "<m>U16</m>. Left and right go through the factory presets, then your saved ones. A "
            "<m>*</m> after the name means the sound has changed since it was saved.")]
    s += screens([("synth_preset_list", "Enter on Perform: every preset"),
                  ("synth_perform_user_edited", "A user preset with unsaved changes")])
    s += h2("Macros and effects")
    s += [P("Macros shape a factory preset without a full patch editor.")]
    s += table([
        ["Macro", "Changes", "Range"],
        ["Brightness", "Filter cutoff, or FM index", "±2 octaves"],
        ["Resonance", "Filter resonance (not on FM presets)", ""],
        ["Attack, Release", "Amp and filter envelope times", "/8 to x8, /4 to x4"],
        ["Character", "Detune on pads, index decay on FM, sub level on mono", ""],
        ["Glide", "Mono presets only", "0 to 400ms"],
        ["Ensemble, delay, reverb", "The effect settings", ""],
    ], [70, CONTENT_W - 70 - 62, 62])
    s += [P("The first five read 0 for the preset as designed. Filter, detune, FM, glide and the "
            "effects change notes already sounding; attack and release apply from the next note.")]
    s += screens([("synth_sound", "Sound: macros and effects"),
                  ("synth_save_as", "Save as new asks for a name")])
    s += h2("Saving")
    s += bullets([
        "<b>Save as new</b> asks for a name and takes the first free user slot.",
        "On a user preset, <b>Save</b> overwrites it and <b>Delete</b> removes it.",
        "<b>Revert</b> goes back to the saved sound.",
    ])
    s += h2("Guitar setup")
    s += [P("<b>Pickup mode</b> is <m>Auto</m>, <m>Mono</m> (one channel per string, for a "
            "TriplePlay) or <m>Poly</m> (one channel). <b>First channel</b> and <b>String order</b> "
            "say which channel is which string. <b>Bend range</b> matches the guitar's, "
            "<b>Velocity gate</b> drops ghost notes, and <b>Hold-off</b> waits a few milliseconds "
            "to filter the glitches a pickup makes on the attack.")]
    s += screens([("synth_guitar", "Guitar setup"), ("synth_keys", "Keys: play from the keyboard")])
    s += h2("Program change and MIDI learn")
    s += [P("Program change 0 to 15 picks <m>F01</m> to <m>F16</m>, and 16 to 31 picks <m>U01</m> "
            "to <m>U16</m>. To learn a control, select a macro on MIDI learn, press <k>Enter</k>, "
            "then move the control: that CC on that channel now sets the macro from 0 to 100%. "
            "<k>Del</k> clears it. Each control drives one macro.")]
    s += screens([("synth_learn", "MIDI learn"),
                  ("synth_monitor", "Monitor: U is USB and D is DIN")])

    # ---- Sequencer
    s += chapter("SEQ", "Sequencer",
                 "Eight tracks of steps, each sent to the internal synth or to your gear, with "
                 "arps and MIDI effects on top.")
    s += big_screen("seq_patterns", "Patterns: all 8 tracks and the playhead")
    s += table([
        ["Page", "What's on it"],
        ["<m>1 Patterns</m>", "All 8 tracks of the pattern. Up and down, or <k>1</k> to "
         "<k>8</k>, pick a track. Left and right change pattern; <k>-</k> and <k>=</k> change "
         "tempo"],
        ["<m>2 Steps</m>", "The selected track's steps, 16 at a time"],
        ["<m>3 Track</m>", "Output, channel, length, step size, mute, arp and MIDI effects"],
        ["<m>4 Project</m>", "Tempo, clock, the synth's preset, pattern length, clearing, and 8 "
         "save slots"],
        ["<m>5 System</m>", "Settings shared by every mode"],
    ], [66, CONTENT_W - 66])
    s += [P("<k>Space</k> starts and stops on every page. On Patterns, <k>m</k> mutes the track, "
            "<k>t</k> taps the tempo, <k>r</k> arms recording, and <k>Enter</k> opens Steps.")]
    s += h2("Where tracks go")
    s += [P("Each track goes to an <b>output</b>: <m>MIDI out</m> (USB and DIN together), the "
            "internal <m>Synth</m>, or a synth profile from the SD card. Routing is by channel, so "
            "if any track sends a channel to the synth, every note on that channel goes there. "
            "Clock always goes out. A new project starts with track 1 on the synth, so it makes "
            "sound on headphones straight away.")]
    s += h2("Editing steps")
    s += screens([("seq_steps", "Steps: notes, velocity bars and ratchets"),
                  ("seq_steps_keys", "Key entry: the keys become a piano")])
    s += table([
        ["Key", "On the Steps page"],
        ["Arrows", "Move the cursor. Up and down move 8 steps; past 16, the grid pages"],
        ["<k>Enter</k>", "Add the track's last note to an empty step, or clear a step"],
        ["<k>Del</k>", "Clear the step"],
        ["<k>n  v  g  p  x</k>", "Pick what <k>-</k> and <k>=</k> change: note, velocity, gate, "
         "probability or ratchet"],
        ["<k>-  =</k>", "Change it. <k>Shift</k> moves an octave, or 10, or 25%"],
        ["<k>e</k>", "Key entry: <k>a</k> is C, <k>-</k> and <k>=</k> change octave, <k>Enter</k> "
         "moves on, <k>`</k> leaves"],
        ["<k>r</k>", "Recording on or off"],
    ], [62, CONTENT_W - 62])
    s += [P("A filled step is orange on a synth track and blue on a MIDI track. A dim note name "
            "means the step's probability is under 100%, the bar is velocity, and <m>x3</m> is a "
            "ratchet.")]
    s += h2("Recording")
    s += [P("In key entry while stopped, each key adds that note to the cursor's step, or removes "
            "it. While playing, the keys play the track live, and with recording on they're "
            "written in, on the nearest step, with their velocity and a gate from how long they "
            "were held. Notes from USB or DIN record the same way.")]
    s += h2("Arps and MIDI effects")
    s += screens([("seq_track", "Track: output, length and arp"),
                  ("seq_track_scrolled", "Further down: the MIDI effects")])
    s += table([
        ["Setting", "Choices"],
        ["Arp", "Off, Up, Down, Up-down, Random, As played, with rate, octaves and gate"],
        ["Transpose, Chord", "Chord adds Octave, Fifth, Power, Major, Minor, Sus2, Sus4, Major 7 "
         "or Minor 7"],
        ["Scale, Root", "Chromatic, Major, Minor, Dorian, Phrygian, Lydian, Mixolydian, Harmonic "
         "minor, and both pentatonics"],
        ["Echo", "Repeats, time and decay"],
        ["Humanize", "Timing and velocity"],
        ["Velocity", "As played, Fixed, Scale or Compress, with an amount"],
    ], [70, CONTENT_W - 70])
    s += h2("Saving projects")
    s += [P("The project in use is kept in flash and saved 5 seconds after your last edit, so it "
            "survives a restart. Project has 8 save slots; saving over a used slot, loading and "
            "starting a new project all ask first.")]
    s += screens([("seq_project", "Project: tempo, clock and slots"),
                  ("seq_patterns_queued_rec", "A queued pattern, and recording armed")])

    # ---- LFO
    s += chapter("LFO", "LFO",
                 "16 slots, each sending an LFO or an envelope to one CC on its own channel. "
                 "There's no internal synth in this mode: it's all for your gear.")
    s += big_screen("lfo_slots", "Slots: each slot's CC, channel and live value")
    s += table([
        ["Page", "What's on it"],
        ["<m>1 Slots</m>", "The 16 slots, 8 at a time. Up and down pick a slot, left and right "
         "switch eights, <k>Enter</k> edits, <k>Del</k> turns a slot off, <k>l</k> loads a setup"],
        ["<m>2 Edit</m>", "The slot's source, device, channel, CC, low and high, then the LFO or "
         "envelope"],
        ["<m>3 Scope</m>", "The slot's value over the last 6 seconds"],
        ["<m>4 Clock</m>", "Tempo, clock source, sending clock, CC rate, which notes fire "
         "envelopes, and reset"],
        ["<m>5 System</m>", "Settings shared by every mode"],
    ], [66, CONTENT_W - 66])
    s += [P("<k>Space</k> starts and stops, <k>t</k> taps the tempo, and <k>-</k> and <k>=</k> "
            "change it on Slots. On the internal clock the LFOs start moving as soon as the mode "
            "starts.")]
    s += h2("LFOs")
    s += screens([("lfo_edit_lfo", "Edit: an LFO slot"), ("lfo_scope", "Scope: the last 6 seconds")])
    s += [P("Shapes are <m>Sine</m>, <m>Triangle</m>, <m>Ramp</m>, <m>Saw</m>, <m>Square</m>, "
            "<m>S&amp;H</m> and <m>Smooth rnd</m>. Periods go from 1/16 to 16 bars, so they follow "
            "the tempo. <b>Phase</b> offsets a slot against the others, and <b>Restart on note</b> "
            "starts the cycle again on each incoming note. Set Low above High to turn a slot "
            "upside down.")]
    s += h2("Envelopes")
    s += screens([("lfo_edit_env", "Edit: an envelope slot"), ("lfo_scope_env", "An envelope firing")])
    s += [P("Envelopes fire on notes coming in over USB or DIN, from the channel set by <b>Notes "
            "from</b> on Clock, or any. Those notes aren't passed on. <m>Every note</m> fires on "
            "each note, <m>Legato</m> only on a note that starts while none are held, and "
            "<m>Each bar</m> once a bar with no notes needed. Times run from 0 to 4 bars; "
            "<b>One shot</b> runs through decay and release however short the note.")]
    s += h2("Clock and CC rate")
    s += screens([("lfo_clock", "Clock")], cols=2)
    s += [P("On the internal clock, <b>Send clock</b> sends MIDI clock and Start/Stop so other "
            "gear follows. On an external clock, start, stop and tempo come in over USB or DIN, "
            "and nothing is sent back.")]
    s += [P("<b>CC rate</b> <m>Normal</m> sends at most 4 CCs every 2 ticks across all slots, about "
            "384 a second at 120 BPM, which a DIN cable handles easily. <m>Fast</m> doubles it, "
            "for USB only. Only changed values are sent, so slow LFOs barely use any.")]

    # ---- Device presets
    s += chapter("MIDI", "Device presets",
                 "LFO mode knows the CCs of real gear from charts on the SD card, and has "
                 "ready-made setups for each device. It never sends a CC that would save, erase "
                 "or reset a device.")
    s += big_screen("lfo_slots_devices", "Slots on devices, with names from their charts")
    s += [CondPageBreak(250), P("The devices", "h2")]
    s += table(device_rows(), [CONTENT_W - 150, 56, 42, 52])
    s += [P("Charts come from the <m>pencilresearch/midi</m> database, which covers about 490 "
            "devices. Any chart from it can be copied onto the card unchanged, up to 32. Charts "
            "are CC BY-SA 4.0.", "dim")]
    s += h2("Picking a device and a CC")
    s += screens([("lfo_device_picker", "Enter on Device"),
                  ("lfo_cc_picker", "Enter on CC: the chart by section")])
    s += [P("On the Edit page, <k>Enter</k> on <b>Device</b> lists your synth profiles and then "
            "every chart. On a chart, <k>Enter</k> on <b>CC</b> lists its CCs by section, and "
            "picking one sets Low and High to its whole range. <k>-</k> and <k>=</k> on the CC row "
            "step through the chart. A CC with a few modes is tagged <m>step</m>, one with two "
            "<m>sw</m>, and their values show by name.")]
    s += screens([("lfo_edit_device", "Value names, like Bright room"),
                  ("lfo_cc_picker_deluge", "The Deluge chart's 128 CCs")])
    s += h2("Blocked CCs")
    s += [P("Some CCs act once or change a setting the device saves, so sweeping them would do "
            "damage: on a Bad Mood, any value on CC 56 is a factory reset. A CC is blocked "
            "when:")]
    s += bullets([
        "its chart gives every value the same meaning, like <m>0-127: Erase</m>;",
        "its name says save, erase, undo, copy, retrigger, overdub, stop, record, reset, factory, "
        "write, exit, menu, press, tap tempo or bank select;",
        "its chart says it's saved globally;",
        "or it's 120 to 127, MIDI's channel mode messages, like All sound off.",
    ])
    s += [P("Blocked CCs aren't listed, and <k>-</k> and <k>=</k> skip them. A slot that lands on "
            "one anyway shows <font color=\"#FF5A55\">blocked</font> and sends nothing on that CC "
            "and channel.")]
    s += h2("Loading a setup")
    s += screens([("lfo_load_setup", "l on Slots: this device's setups"),
                  ("lfo_load_setup_confirm", "Slots in use are replaced only after a yes")])
    s += [P("<k>l</k> on Slots lists the selected slot's device's setups. If the slot has no device "
            "yet, it lists the devices first. A setup fills one to four slots from the selected one "
            "on, and sets them to the device. The Chase Bliss setups send on channel 2, those "
            "pedals' default.")]
    s += h2("Writing your own setups")
    s += [P("Setups are text files in <m>/midi/setups</m>, named like the device's chart:")]
    s += code("""
channel = 2        # optional: the channel these slots send on

setup = Slow filter swell
lfo: cc = Cutoff, shape = sine, period = 4 bars, low = 20, high = 100
lfo: cc = Resonance, shape = triangle, period = 8 bars, low = 10, high = 60

setup = Swell on each note
env: cc = Mix, trigger = note, attack = 1/8, decay = 1/2, sustain = 40, release = 1 bar
""")
    s += bullets([
        "<m>cc</m> is a name from the chart, in any case, or a number. Names a chart repeats, like "
        "the Deluge's Attacks, need the number.",
        "LFO lines take <m>shape</m> (sine, triangle, ramp, saw, square, s&amp;h, smooth), "
        "<m>period</m>, <m>phase</m> and <m>restart</m>.",
        "Envelope lines take <m>trigger</m> (note, legato, bar), <m>oneshot</m>, <m>attack</m>, "
        "<m>decay</m>, <m>sustain</m> and <m>release</m>.",
        "Both take <m>low</m>, <m>high</m> and <m>channel</m>; low and high default to the CC's "
        "range.",
        "Lengths are written like the Edit page shows them (1/16, 1/8T, 2 bars) and snap to the "
        "nearest it offers. Up to 8 setups a file, 4 lines each.",
    ])
    s += h2("Notes on the gear")
    s += bullets([
        "Chase Bliss pedals take MIDI on a TRS jack; the original Brothers needs a Midibox.",
        "Brothers '82 has no official chart; its chart comes from one checked on a pedal.",
        "Woovebox only takes cutoff from outside; its other CCs press its buttons, so they're "
        "blocked.",
        "Pluto's manual only lists the CCs it sends. Whether it responds to them is unchecked.",
        "On the Deluge, CCs reach whichever track MIDI Follow is following. On the Circuit "
        "Rhythm, the track on the slot's channel.",
    ])

    # ---- SD card
    s += chapter("SD", "The SD card",
                 "Nothing on the card is required. Without one, the board runs with its "
                 "built-in profiles and no device charts.")
    s += code("""
/profiles/                synth profiles, one .txt per synth
/midi/devices/            device CC charts, pencilresearch CSV
/midi/setups/             ready-made LFO setups, one .txt per device
""")
    s += [P("The firmware repo's <m>midi/</m> folder is ready to copy to the card as "
            "<m>/midi</m>. Files are read at start-up; a mistake in one is listed on the splash "
            "with its file and line, and the rest still load.")]
    s += h2("Synth profiles")
    s += [P("A profile names a synth's CCs, so the Track and LFO pages show <m>74 Cutoff</m> "
            "instead of <m>CC74</m>, and can set the channel it listens on. Up to 24 CCs, and 16 "
            "profiles including the two built in: <m>MIDI out</m>, and the internal <m>Synth</m>.")]
    s += code("""
name = Minilogue XD
channel = 3
port = midi        # midi: USB and DIN; synth: the Cardputer's own
43 = Cutoff
44 = Resonance
""")
    s += [P("Tracks save a profile by its number in name order, so a new file that sorts first "
            "shifts the others. LFO slots save it by name, so they don't move.", "dim")]

    # ---- System
    s += chapter("SYS", "System",
                 "The last page in every mode holds the settings that belong to the board.")
    s += screens([("system", "System"), ("system_scrolled", "Further down")])
    s += table([
        ["Row", "What it does"],
        ["USB role", "Device, for a computer, or Host, for a USB MIDI controller. Changing it "
         "restarts"],
        ["Connection", "What's on the other end of USB"],
        ["USB traffic", "MIDI in, and in host mode packets out and errors"],
        ["Volume", "Output level, 0dB at the default. 1dB steps, or 6dB with Shift"],
        ["Brightness", "5 to 100%"],
        ["SD card", "<k>Enter</k> runs a write and read test"],
        ["Flash storage", "Space used for presets and projects"],
        ["Diagnostics", "CPU, voices, underruns, memory, task stacks, last key and uptime"],
        ["Flash mode", "Restarts into the flasher"],
        ["Startup sound", "On or off"],
        ["Press any key", "Whether the splash waits for a key"],
        ["Battery", "Charge and voltage, or charging, or switched off"],
    ], [64, CONTENT_W - 64])
    s += [P("Settings are saved a couple of seconds after the last change.", "dim")]
    s += h2("USB host mode")
    s += [P("In <m>Host</m> mode the Cardputer powers and reads a USB MIDI controller, like a "
            "minichord, or a USB MIDI interface such as an H4MIDI. To get back to a computer, "
            "hold <k>`</k> at power-on.")]
    s += screens([("system_host_minichord", "Host mode with a minichord"),
                  ("diagnostics", "Diagnostics")])
    s += h2("Updating the firmware")
    s += [P("Press <k>Fn+b</k> on a running board and confirm, or switch it off and hold the "
            "<m>G0</m> button while plugging in USB. Then flash from the firmware repo with "
            "<m>pio run -e app -t upload</m>. Your presets, projects and settings stay.")]

    # ---- Quick reference
    s += chapter("REF", "Quick reference")
    s += table([
        ["Everywhere", ""],
        ["<k>Tab</k> / <k>Fn+1-9</k>", "Next page / go to a page"],
        ["<k>Fn+`</k>", "Mode menu"],
        ["<k>Fn+x</k>", "Panic"],
        ["<k>`</k> at power-on", "Start as a USB device, with the mode menu open"],
    ], [80, CONTENT_W - 80])
    s += table([
        ["Guitar Synth", ""],
        ["Left, right", "Preset, on Perform"],
        ["<k>Enter</k>", "Preset list, on Perform"],
        ["<k>Enter</k>, move a control", "Learn it, on MIDI learn"],
    ], [80, CONTENT_W - 80])
    s += table([
        ["Sequencer", ""],
        ["<k>Space</k>", "Play and stop"],
        ["<k>m</k>  <k>t</k>  <k>r</k>", "Mute, tap tempo, record, on Patterns"],
        ["<k>e</k>", "Key entry, on Steps"],
        ["<k>n v g p x</k>", "Note, velocity, gate, probability, ratchet"],
    ], [80, CONTENT_W - 80])
    s += table([
        ["LFO", ""],
        ["<k>Space</k>  <k>t</k>", "Play and stop, tap tempo"],
        ["<k>l</k>", "Load a setup, on Slots"],
        ["<k>Enter</k> on Device or CC", "Pick from a list, on Edit"],
        ["<k>Del</k>", "Turn the slot off, on Slots"],
    ], [80, CONTENT_W - 80])
    return s


def main():
    global ST, SHOTS
    OUT.mkdir(parents=True, exist_ok=True)
    font = OUT / "BayMudPixel.ttf"
    build_pixel_font(font)
    pdfmetrics.registerFont(TTFont("Pixel", str(font)))
    # So <b> in body text is Helvetica-Bold, and the pixel font has no bold of its own.
    registerFontFamily("Helvetica", normal="Helvetica", bold="Helvetica-Bold",
                       italic="Helvetica-Oblique", boldItalic="Helvetica-BoldOblique")
    registerFontFamily("Pixel", normal="Pixel", bold="Pixel", italic="Pixel", boldItalic="Pixel")
    SHOTS = render_screens()
    ST = styles()
    commit = subprocess.run(["git", "log", "-1", "--format=%h %cd", "--date=format:%B %Y"],
                            cwd=ROOT, capture_output=True, text=True).stdout.strip()
    version = f"Firmware {commit}" if commit else "Firmware"
    doc = Manual(PDF, title="Bay Mud Cardputer manual", author="Bay Mud Cardputer",
                 subject="User manual for the Bay Mud Cardputer-ADV firmware")
    doc.multiBuild(story(version))
    print(f"wrote {PDF.relative_to(ROOT)}")


SHOTS = None

if __name__ == "__main__":
    sys.exit(main())
