#!/usr/bin/env python3
"""Builds the user manuals in the splash screen's look, as PDFs and as web pages.

- Bay Mud's, docs/bay-mud-manual.pdf
- Workshop Cardputer's, docs/workshop-manual.pdf
- Sistra Cardputer's, docs/sistra-manual.pdf
- All three as HTML, with their PDFs, in host/out/manual/site/manual/, which web/build.py puts
  on the web flasher under /manual/. The pages use the site's stylesheet, web/src/site.css,
  and the pixel font, which goes in host/out/manual/site/pixel.ttf

What they say is in tools/manual_content.py, written once and drawn both ways. Pages are
black like the splash, headings are set in the device's own 5x7 pixel font (turned into a
TrueType font from firmware/components/ui/src/font5x7.h), and the screenshots are drawn by
the same UI code as the board, through tools/ui_render.

Needs reportlab, fonttools and Pillow. Run from host/:

    python3 tools/make_manual.py
"""
import dataclasses
import html
import pathlib
import re
import shutil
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

import manual_content as content

HOST = pathlib.Path(__file__).resolve().parent.parent
ROOT = HOST.parent
OUT = HOST / "out" / "manual"
SITE = OUT / "site"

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
# The words in the text that are keys, and those on the screen.
KEY_INK = "#FFB020"
SCREEN_INK = "#00FFC8"

# Each manual can have its own colours, as its firmware does (ui::Theme). Bay Mud's are the
# ones above; Sistra Cardputer's come from components/sistra/src/theme.cpp and its splash.
COLOR_NAMES = ("BLACK", "BG", "PANEL", "PANEL_HI", "LINE", "TEXT", "TEXT_DIM", "ACCENT",
               "GOOD", "WARN", "BAD", "INFO", "SKULL", "MINT", "MINT_LIGHT", "KEY_INK",
               "SCREEN_INK")
DEFAULT_COLORS = {name: globals()[name] for name in COLOR_NAMES}
SISTRA_COLORS = {
    "BLACK": colors.HexColor("#000000"),
    "BG": colors.HexColor("#000000"),
    "PANEL": colors.HexColor("#131224"),
    "PANEL_HI": colors.HexColor("#221F45"),
    "LINE": colors.HexColor("#393570"),
    "TEXT": colors.HexColor("#E4F4EF"),
    "TEXT_DIM": colors.HexColor("#9D9ACF"),
    "ACCENT": colors.HexColor("#72D3C2"),   # the logo's mint: pills
    "GOOD": colors.HexColor("#8EE0B4"),
    "WARN": colors.HexColor("#E99B4E"),
    "BAD": colors.HexColor("#F27F86"),
    "INFO": colors.HexColor("#8F8CF0"),
    "SKULL": colors.HexColor("#635CC4"),    # the rule: violet
    "MINT": colors.HexColor("#F29C8E"),     # titles: coral
    "MINT_LIGHT": colors.HexColor("#C4F2E8"),
}
# Clackputer's greys, from components/clack/src/theme.cpp.
CLACK_COLORS = {
    "BLACK": colors.HexColor("#0A0A0A"),
    "BG": colors.HexColor("#0A0A0A"),
    "PANEL": colors.HexColor("#1A1A1A"),
    "PANEL_HI": colors.HexColor("#2B2B2B"),
    "LINE": colors.HexColor("#333333"),
    "TEXT": colors.HexColor("#E8E8E8"),
    "TEXT_DIM": colors.HexColor("#888888"),
    "ACCENT": colors.HexColor("#E8E8E8"),
    "GOOD": colors.HexColor("#E8E8E8"),
    "WARN": colors.HexColor("#B8B8B8"),
    "BAD": colors.HexColor("#E8E8E8"),
    "INFO": colors.HexColor("#B8B8B8"),
    "SKULL": colors.HexColor("#888888"),
    "MINT": colors.HexColor("#E8E8E8"),
    "MINT_LIGHT": colors.HexColor("#BDBDBD"),
    "KEY_INK": "#FFFFFF",
    "SCREEN_INK": "#BDBDBD",
}


def use_colors(book):
    globals().update({**DEFAULT_COLORS, **(book.colors or {})})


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

# ---- The manuals ----

@dataclasses.dataclass
class Book:
    key: str        # its folder on the site, and its PDF's name there
    name: str
    short: str      # the start of its name, for the site's bar on a phone
    pdf: pathlib.Path
    pill: str       # the header's pill before the first chapter
    footer: str
    splash: str     # the screen its cover art is cut from, and where
    crop: tuple
    lines: list     # the cover's lines: (name, what it is)
    subject: str
    story: object   # makes its blocks
    colors: dict = None  # its palette, or Bay Mud's


# The source, linked from the bar and the footer of every page.
REPO = "https://github.com/philmillman/cardputer-suite"

BOOKS = [
    Book("bay-mud", "Bay Mud", "Bay Mud", ROOT / "docs" / "bay-mud-manual.pdf", "BAY MUD", "BAY MUD CARDPUTER",
         "splash_waiting", (0, 0, 960, 440),
         [("Guitar Synth", "six voices from a MIDI guitar"),
          ("Sequencer", "8 tracks, arps and MIDI effects"),
          ("LFO", "16 LFOs and envelopes on CCs")],
         "User manual for Bay Mud, firmware for the M5Stack Cardputer-ADV", content.bay_mud),
    Book("workshop", "Workshop Cardputer", "Workshop", ROOT / "docs" / "workshop-manual.pdf", "WORKSHOP",
         "WORKSHOP CARDPUTER", "cards_splash_waiting", (0, 0, 960, 430),
         [("Cards", "the Workshop Computer's catalogue"),
          ("Write", "to the card in a Computer's slot"),
          ("WiFi", "fetch firmware with no laptop")],
         "User manual for Workshop Cardputer, firmware for the M5Stack Cardputer-ADV",
         content.workshop),
    Book("sistra", "Sistra Cardputer", "Sistra", ROOT / "docs" / "sistra-manual.pdf", "SISTRA",
         "SISTRA CARDPUTER", "sistra_splash_waiting", (0, 0, 960, 428),
         [("Steps", "16 tracks, locks on any step"),
          ("Samples", "from the SD card and the mic"),
          ("Memory", "109s of flash")],
         "User manual for Sistra Cardputer, firmware for the M5Stack Cardputer-ADV",
         content.sistra, SISTRA_COLORS),
    Book("clackputer", "Clackputer", "Clackputer", ROOT / "docs" / "clackputer-manual.pdf",
         "CLACK", "CLACKPUTER", "clack_splash_waiting", (0, 0, 960, 466),
         [("Pads", "55 keys, buttons and latches"),
          ("Loops", "eight, built up by playing"),
          ("Effects", "for each loop, and on them all")],
         "User manual for Clackputer, firmware for the M5Stack Cardputer-ADV",
         content.clackputer, CLACK_COLORS),
]
BOOK = BOOKS[0]


# ---- Screens ----

def render_screens():
    subprocess.run(["make", "build/ui_render"], cwd=HOST, check=True,
                   stdout=subprocess.DEVNULL)
    shots = OUT / "screens"
    shots.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(HOST / "build/ui_render"), str(shots), "4"], cwd=HOST, check=True,
                   stdout=subprocess.DEVNULL)
    # Each cover is its splash art without the lines under it.
    for book in BOOKS:
        Image.open(shots / f"{book.splash}.png").crop(book.crop).save(cover_path(book))
    return shots


def cover_path(book):
    return OUT / f"cover-{book.key}.png"


def screen_names(blocks):
    for b in blocks:
        if b[0] == "screens":
            yield from (name for name, _ in b[1])
        elif b[0] == "big":
            yield b[1]


# ---- PDF styles ----

def styles():
    s = {}
    s["body"] = ParagraphStyle("body", fontName="Helvetica", fontSize=8.6, leading=12.4,
                               textColor=TEXT, spaceAfter=5)
    s["dim"] = ParagraphStyle("dim", parent=s["body"], textColor=TEXT_DIM, fontSize=7.8,
                              leading=11)
    s["h1"] = ParagraphStyle("H1", fontName="Pixel", fontSize=20, leading=24, textColor=MINT,
                             spaceAfter=4)
    s["title"] = ParagraphStyle("title", parent=s["h1"])
    # keepWithNext, so a heading never ends a page without what's under it.
    s["h2"] = ParagraphStyle("H2", fontName="Pixel", fontSize=10, leading=14, textColor=ACCENT,
                             spaceBefore=8, spaceAfter=4, keepWithNext=1)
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
SHOTS = None
SECTION = {"code": "", "title": ""}


def markup(text):
    """<k>Fn+x</k> marks a key, in KEY_INK, and <m>Synth</m> what's on screen, in SCREEN_INK;
    both in the pixel font."""
    text = re.sub(r"<k>(.*?)</k>", rf'<font name="Pixel" size="7.4" color="{KEY_INK}">\1</font>', text)
    text = re.sub(r"<m>(.*?)</m>", rf'<font name="Pixel" size="7.4" color="{SCREEN_INK}">\1</font>', text)
    return text


def para(text, style="body"):
    return Paragraph(markup(text), ST[style])


class Mark(Flowable):
    """Sets the header's section when it's drawn."""

    def __init__(self, code, title):
        super().__init__()
        self.code, self.title = code, title
        self.width = self.height = 0

    def draw(self):
        SECTION["code"], SECTION["title"] = self.code, self.title


class Rule(Flowable):
    def __init__(self, thickness=1.2, space=6):
        super().__init__()
        self.color, self.thickness, self.space = SKULL, thickness, space

    def wrap(self, w, h):
        self.width = w
        return w, self.space

    def draw(self):
        self.canv.setStrokeColor(self.color)
        self.canv.setLineWidth(self.thickness)
        self.canv.line(0, self.space / 2, self.width, self.space / 2)


def pdf_table(rows, widths, header=True):
    data = []
    for r, row in enumerate(rows):
        style = "head" if header and r == 0 else "cell"
        data.append([para(c, style) for c in row])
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


def pdf_code(text):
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


def pdf_screen(name, caption, width):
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


def pdf_screens(pairs, cols=2):
    gap = 8
    width = (CONTENT_W - gap * (cols - 1)) / cols - 4
    cells = [pdf_screen(n, c, width) for n, c in pairs]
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


def pdf_flowables(blocks):
    out = []
    for b in blocks:
        kind = b[0]
        if kind == "chapter":
            _, code, title, lede = b
            out += [PageBreak(), Mark(code, title), para(title, "h1"), Rule()]
            if lede:
                out.append(para(lede, "lede"))
        elif kind == "h2":
            out += [CondPageBreak(b[2]), para(b[1], "h2")]
        elif kind == "p":
            out.append(para(b[1], b[2]))
        elif kind == "bullets":
            out += [Paragraph(markup(t), ST["bullet"], bulletText="•") for t in b[1]]
        elif kind == "table":
            out += pdf_table(b[1], b[2], b[3])
        elif kind == "code":
            out += pdf_code(b[1])
        elif kind == "screens":
            out += pdf_screens(b[1], b[2])
        elif kind == "big":
            out += [pdf_screen(b[1], b[2], CONTENT_W - 4), Spacer(1, 8)]
        elif kind == "sdtool":
            pass  # web only
        else:
            raise ValueError(f"unknown block {kind}")
    return out


# ---- PDF page furniture ----

PAGE_W, PAGE_H = A5
MARGIN = 13 * mm
HEADER_H = 20
CONTENT_W = PAGE_W - 2 * MARGIN
assert abs(CONTENT_W - content.W) < 0.1, CONTENT_W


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
    code_text = SECTION["code"] or BOOK.pill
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
    canvas.drawString(MARGIN, 5.5 * mm, BOOK.footer)
    canvas.setFillColor(MINT)
    canvas.drawRightString(PAGE_W - MARGIN, 5.5 * mm, "MANUAL")
    canvas.restoreState()


class ManualDoc(BaseDocTemplate):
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
    def __init__(self, book, version):
        super().__init__()
        self.book, self.version = book, version

    def wrap(self, w, h):
        return PAGE_W, PAGE_H - 1

    def draw(self):
        c = self.canv
        x0, y0, x1, y1 = self.book.crop
        art_w = PAGE_W - 24
        art_h = art_w * (y1 - y0) / (x1 - x0)
        c.drawImage(str(cover_path(self.book)), 12, PAGE_H - 70 - art_h, art_w, art_h)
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
        for name, line in self.book.lines:
            c.setFillColor(ACCENT)
            c.drawRightString(PAGE_W / 2 - 6, y, name)
            c.setFillColor(TEXT_DIM)
            c.drawString(PAGE_W / 2 + 6, y, line)
            y -= 15
        c.setFillColor(MINT)
        c.setFont("Pixel", 9)
        c.drawCentredString(PAGE_W / 2, 52, "Press any key")
        c.setFillColor(TEXT_DIM)
        c.setFont("Pixel", 6)
        c.drawCentredString(PAGE_W / 2, 30, self.version)


def build_pdf(book, blocks, version):
    global BOOK
    BOOK = book
    SECTION["code"] = SECTION["title"] = ""
    toc = TableOfContents()
    toc.levelStyles = [ParagraphStyle("toc", fontName="Pixel", fontSize=9, leading=17,
                                      textColor=TEXT)]
    toc.dotsMinLevel = 0
    story = [NextPageTemplate("page"), Cover(book, version), NextPageTemplate("page"),
             PageBreak(), Mark("CONTENTS", ""), para("Contents", "title"), Rule(),
             Spacer(1, 6), toc]
    story += pdf_flowables(blocks)
    doc = ManualDoc(book.pdf, title=f"{book.name} manual", author="Bay Mud Cardputer",
                    subject=book.subject)
    doc.multiBuild(story)
    print(f"wrote {book.pdf.relative_to(ROOT)}")


# ---- HTML ----

def html_markup(text):
    """The same mini-markup as the PDF's, as HTML."""
    text = re.sub(r"<k>(.*?)</k>", r"<kbd>\1</kbd>", text)
    text = re.sub(r"<m>(.*?)</m>", r'<span class="m">\1</span>', text)

    def font(match):
        attrs = dict(re.findall(r'(\w+)="([^"]*)"', match.group(1)))
        cls = ' class="px"' if attrs.get("name") == "Pixel" else ""
        style = f' style="color:{attrs["color"]}"' if "color" in attrs else ""
        return f"<span{cls}{style}>"

    text = re.sub(r"<font([^>]*)>", font, text)
    return text.replace("</font>", "</span>")


def slug(text, seen):
    base = re.sub(r"[^a-z0-9]+", "-", re.sub(r"<[^>]+>", "", text).lower()).strip("-")
    name, n = base, 2
    while name in seen:
        name, n = f"{base}-{n}", n + 1
    seen.add(name)
    return name


def html_figure(name, caption, cls=""):
    alt = html.escape(re.sub(r"<[^>]+>", "", caption), quote=True)
    return (f'<figure{cls}><img src="img/{name}.png" width="960" height="540" alt="{alt}" '
            f'loading="lazy"><figcaption>{html.escape(caption)}</figcaption></figure>')


# The SD card page's tools, by name, cut from its markup between <!-- tool:x --> and
# <!-- /tool:x -->, so a manual shows the same controls as the page.
SD_PAGE = ROOT / "web" / "src" / "sd" / "index.html"


def sd_tools():
    text = SD_PAGE.read_text()
    found = dict(re.findall(r"<!-- tool:([\w-]+) -->(.*?)<!-- /tool:\1 -->", text, re.S))
    for name in ("unsupported", "card", "baymud", "sistra", "workshop"):
        if name not in found:
            raise SystemExit(f"make_manual.py: no tool:{name} in {SD_PAGE}")
    return found


def html_sd_tool(section, intro, seen):
    tools = sd_tools()
    return (f'<div class="sd-tool"><h3 id="{slug("Fill the SD card from here", seen)}">'
            f"Fill the SD card from here</h3><p>{html_markup(intro)}</p>"
            f'{tools["unsupported"]}{tools["card"]}{tools[section]}</div>')


def html_blocks(blocks):
    out, toc, seen = [], [], set()
    open_section = False
    for b in blocks:
        kind = b[0]
        if kind == "chapter":
            _, code, title, lede = b
            if open_section:
                out.append("</section>")
            anchor = slug(code, seen)
            toc.append((anchor, code, title))
            out.append(f'<section id="{anchor}"><div class="chapter-head">'
                       f'<span class="pill">{html.escape(code)}</span>'
                       f'<h2>{html_markup(title)}</h2></div>')
            if lede:
                out.append(f'<p class="lede">{html_markup(lede)}</p>')
            open_section = True
        elif kind == "h2":
            out.append(f'<h3 id="{slug(b[1], seen)}">{html_markup(b[1])}</h3>')
        elif kind == "p":
            cls = ' class="dim"' if b[2] == "dim" else ""
            out.append(f"<p{cls}>{html_markup(b[1])}</p>")
        elif kind == "bullets":
            out.append("<ul>" + "".join(f"<li>{html_markup(t)}</li>" for t in b[1]) + "</ul>")
        elif kind == "table":
            _, rows, widths, header = b
            total = sum(widths)
            cols = "".join(f'<col style="width:{100 * w / total:.1f}%">' for w in widths)
            body = rows[1:] if header else rows
            head = ""
            if header:
                head = "<thead><tr>" + "".join(f"<th>{html_markup(c)}</th>" for c in rows[0]) \
                    + "</tr></thead>"
            trs = "".join("<tr>" + "".join(f"<td>{html_markup(c)}</td>" for c in row) + "</tr>"
                          for row in body)
            out.append(f'<div class="table"><table><colgroup>{cols}</colgroup>{head}'
                       f"<tbody>{trs}</tbody></table></div>")
        elif kind == "code":
            out.append(f"<pre>{html.escape(b[1].strip(chr(10)))}</pre>")
        elif kind == "screens":
            figs = "".join(html_figure(n, c) for n, c in b[1])
            out.append(f'<div class="screens">{figs}</div>')
        elif kind == "big":
            out.append(html_figure(b[1], b[2], ' class="big"'))
        elif kind == "sdtool":
            out.append(html_sd_tool(b[1], b[2], seen))
        else:
            raise ValueError(f"unknown block {kind}")
    if open_section:
        out.append("</section>")
    return "\n".join(out), toc


def build_html(book, blocks, version):
    folder = SITE / "manual" / book.key
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "img").mkdir(parents=True)
    # ui_render's PNGs aren't compressed, at about 1.5MB a screen; compressed, they're 5KB.
    for name in sorted(set(screen_names(blocks))):
        Image.open(SHOTS / f"{name}.png").save(folder / "img" / f"{name}.png", optimize=True)
    shutil.copyfile(cover_path(book), folder / "cover.png")
    shutil.copyfile(book.pdf, folder / f"{book.key}-manual.pdf")

    body, toc = html_blocks(blocks)
    # The SD card page's script, for a manual with one of its tools.
    script = ('<script type="module" src="../../sd/sd.js"></script>\n'
              if any(b[0] == "sdtool" for b in blocks) else "")
    # The bar's Manuals menu (as on web/src/index.html), with this one marked.
    def tab(b):
        if b is book:
            return f'<a href="./" aria-current="page">{b.name} manual</a>'
        return f'<a href="../{b.key}/">{b.name} manual</a>'
    others = "\n".join(tab(b) for b in BOOKS)
    lines = "".join(f"<div><dt>{html.escape(n)}</dt><dd>{html.escape(w)}</dd></div>"
                    for n, w in book.lines)
    contents = "".join(f'<li><a href="#{a}"><span class="pill">{html.escape(c)}</span> '
                       f"{html_markup(t)}</a></li>" for a, c, t in toc)
    # The flasher, with this manual's firmware ticked (web/src/flasher.js reads it).
    flash = f"../../?firmware={book.key.replace('-', '')}"
    # The simulator, on this manual's firmware. Workshop Cardputer has none: writing cards
    # needs a board's USB port (host/sim/README.md).
    sims = {"bay-mud": "baymud", "sistra": "sistra", "clackputer": "clack"}
    sim = f"../../sim/?fw={sims[book.key]}" if book.key in sims else None
    try_cta = f'<a class="cta" href="{sim}">Try it in the browser</a>' if sim else ""
    try_link = f' &middot; <a href="{sim}">Try it in the browser</a>' if sim else ""
    x0, y0, x1, y1 = book.crop
    page = f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{book.name} manual</title>
<meta name="description" content="{html.escape(book.subject)}">
<link rel="stylesheet" href="../../site.css">
</head>
<body class="book-{book.key}">
<nav class="bar" aria-label="Site">
<a class="home" href="../../">Cardputer</a>
<details class="menu">
<summary>Tools</summary>
<div class="menu-list">
<a href="../../">Flasher</a>
<a href="../../sd/">SD tools</a>
<a href="../../presets/">Presets</a>
<a href="../../sim/">Simulator</a>
</div>
</details>
<details class="menu">
<summary>Manuals</summary>
<div class="menu-list">
{others}
<a href="../../changes/">Changes</a>
</div>
</details>
<a class="github" href="{REPO}" aria-label="GitHub"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path fill="currentColor" d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0016 8c0-4.42-3.58-8-8-8z"/></svg><span class="word">GitHub</span></a>
</nav>
<main>
<header class="cover">
<img src="cover.png" width="{x1 - x0}" height="{y1 - y0}" alt="{book.name}'s start-up screen">
<h1><span class="name">{book.name}</span> Manual</h1>
<p class="tagline">Firmware for the M5Stack Cardputer-ADV</p>
<dl class="lines">{lines}</dl>
<p class="cover-links"><a class="cta" href="{flash}">Flash {book.name}</a>{try_cta}<a class="cta" href="{book.key}-manual.pdf" download>Download the PDF</a></p>
<p class="version">{html.escape(version)}</p>
</header>
<nav class="toc" aria-label="Contents">
<h2>Contents</h2>
<ol>{contents}</ol>
</nav>
{body}
</main>
<footer><a href="{flash}">Flash {book.name}</a>{try_link} &middot; <a href="{book.key}-manual.pdf" download>Download the PDF</a> &middot; <a href="{REPO}">Source on GitHub</a></footer>
{script}<script src="../../nav.js"></script>
</body>
</html>
"""
    # The SD card tools find their parts by id, so a chapter can't share one with them.
    ids = re.findall(r'\bid="([^"]+)"', page)
    twice = sorted({i for i in ids if ids.count(i) > 1})
    if twice:
        raise SystemExit(f"make_manual.py: {book.key}'s page uses these ids twice: {', '.join(twice)}")
    (folder / "index.html").write_text(page)
    print(f"wrote {(folder / 'index.html').relative_to(ROOT)}")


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
    # Each firmware's version, as its System page shows it
    # (firmware/components/ui/include/ui/version.h), so a manual can be matched to a board
    # and to the site's changelog.
    header = (ROOT / "firmware/components/ui/include/ui/version.h").read_text()
    constants = {"bay-mud": "kBayMudVersion", "workshop": "kWorkshopVersion",
                 "sistra": "kSistraVersion", "clackputer": "kClackputerVersion"}
    versions = {key: re.search(rf'{name} = "([^"]+)"', header).group(1)
                for key, name in constants.items()}

    if SITE.exists():
        shutil.rmtree(SITE)
    SITE.mkdir(parents=True)
    shutil.copyfile(font, SITE / "pixel.ttf")
    for book in BOOKS:
        use_colors(book)
        ST = styles()
        blocks = book.story()
        version = f"Firmware {versions[book.key]}" + (f", {commit}" if commit else "")
        build_pdf(book, blocks, version)
        build_html(book, blocks, version)
    use_colors(BOOKS[0])


if __name__ == "__main__":
    sys.exit(main())
