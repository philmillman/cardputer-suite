#!/usr/bin/env python3
"""Builds the user manuals in the splash screen's look, as PDFs and as web pages.

- Bay Mud's, docs/manual.pdf
- Workshop Cardputer's, docs/workshop-manual.pdf
- Both as HTML, with their PDFs, in host/out/manual/site/, which web/build.py puts on the
  web flasher under /manual/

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

# ---- The two manuals ----

@dataclasses.dataclass
class Book:
    key: str        # its folder on the site, and its PDF's name there
    name: str
    pdf: pathlib.Path
    pill: str       # the header's pill before the first chapter
    footer: str
    splash: str     # the screen its cover art is cut from, and where
    crop: tuple
    lines: list     # the cover's lines: (name, what it is)
    subject: str
    story: object   # makes its blocks


BOOKS = [
    Book("bay-mud", "Bay Mud", ROOT / "docs" / "manual.pdf", "BAY MUD", "BAY MUD CARDPUTER",
         "splash_waiting", (0, 0, 960, 440),
         [("Guitar Synth", "six voices from a MIDI guitar"),
          ("Sequencer", "8 tracks, arps and MIDI effects"),
          ("LFO", "16 LFOs and envelopes on CCs")],
         "User manual for Bay Mud, firmware for the M5Stack Cardputer-ADV", content.bay_mud),
    Book("workshop", "Workshop Cardputer", ROOT / "docs" / "workshop-manual.pdf", "WORKSHOP",
         "WORKSHOP CARDPUTER", "cards_splash_waiting", (0, 0, 960, 430),
         [("Cards", "the Workshop Computer's catalogue"),
          ("Write", "to the card in a Computer's slot"),
          ("WiFi", "fetch firmware with no laptop")],
         "User manual for Workshop Cardputer, firmware for the M5Stack Cardputer-ADV",
         content.workshop),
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
    """<k>Fn+x</k> marks a key, in amber, and <m>Synth</m> what's on screen, in mint; both in
    the pixel font."""
    text = re.sub(r"<k>(.*?)</k>", r'<font name="Pixel" size="7.4" color="#FFB020">\1</font>', text)
    text = re.sub(r"<m>(.*?)</m>", r'<font name="Pixel" size="7.4" color="#00FFC8">\1</font>', text)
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
        else:
            raise ValueError(f"unknown block {kind}")
    if open_section:
        out.append("</section>")
    return "\n".join(out), toc


def build_html(book, blocks, version):
    folder = SITE / book.key
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "img").mkdir(parents=True)
    # ui_render's PNGs aren't compressed, at about 1.5MB a screen; compressed, they're 5KB.
    for name in sorted(set(screen_names(blocks))):
        Image.open(SHOTS / f"{name}.png").save(folder / "img" / f"{name}.png", optimize=True)
    shutil.copyfile(cover_path(book), folder / "cover.png")
    shutil.copyfile(book.pdf, folder / f"{book.key}-manual.pdf")

    body, toc = html_blocks(blocks)
    current = ' aria-current="page"'
    others = "".join(f'<a href="../{b.key}/"{current if b is book else ""}>{b.name}</a>'
                     for b in BOOKS)
    lines = "".join(f"<div><dt>{html.escape(n)}</dt><dd>{html.escape(w)}</dd></div>"
                    for n, w in book.lines)
    contents = "".join(f'<li><a href="#{a}"><span class="pill">{html.escape(c)}</span> '
                       f"{html_markup(t)}</a></li>" for a, c, t in toc)
    x0, y0, x1, y1 = book.crop
    page = f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{book.name} manual</title>
<meta name="description" content="{html.escape(book.subject)}">
<link rel="stylesheet" href="../manual.css">
</head>
<body>
<nav class="bar" aria-label="Site">
<a href="../../">Flasher</a>
<span class="books">{others}</span>
<a class="pdf" href="{book.key}-manual.pdf" download>PDF</a>
</nav>
<main>
<header class="cover">
<img src="cover.png" width="{x1 - x0}" height="{y1 - y0}" alt="{book.name}'s start-up screen">
<h1><span class="name">{book.name}</span> Manual</h1>
<p class="tagline">Firmware for the M5Stack Cardputer-ADV</p>
<dl class="lines">{lines}</dl>
<p class="version">{html.escape(version)}</p>
</header>
<nav class="toc" aria-label="Contents">
<h2>Contents</h2>
<ol>{contents}</ol>
</nav>
{body}
</main>
<footer><a href="../../">Flash {book.name}</a> &middot; <a href="{book.key}-manual.pdf" download>Download the PDF</a></footer>
</body>
</html>
"""
    (folder / "index.html").write_text(page)
    print(f"wrote {(folder / 'index.html').relative_to(ROOT)}")


CSS = """\
@font-face {
  font-family: "Bay Mud Pixel";
  src: url("pixel.ttf") format("truetype");
  font-display: swap;
}

:root {
  --black: #000000;
  --bg: #0c0e13;
  --panel: #1b1f29;
  --panel-hi: #2c3242;
  --line: #3c4458;
  --text: #ece8df;
  --dim: #8e93a2;
  --accent: #ffb020;
  --skull: #d91f1a;
  --mint: #00ffc8;
  --mint-light: #c8fff0;
  --pixel: "Bay Mud Pixel", ui-monospace, Menlo, monospace;
  color-scheme: dark;
}

* { box-sizing: border-box; }

body {
  margin: 0;
  background: var(--black);
  color: var(--text);
  font: 16px/1.6 system-ui, -apple-system, "Segoe UI", sans-serif;
}

a { color: var(--mint); }

/* The pixel font is 8 pixels to the em, so it stays sharp at multiples of 8px. */
kbd, .m, .px, .pill, h1, h2, h3, th, figcaption, .bar, .tagline, .lines, .version {
  font-family: var(--pixel);
  font-weight: normal;
}

kbd { color: var(--accent); font-size: 16px; }
.m { color: var(--mint); font-size: 16px; }

.bar {
  position: sticky;
  top: 0;
  z-index: 1;
  display: flex;
  flex-wrap: wrap;
  gap: 4px 16px;
  align-items: center;
  padding: 8px 16px;
  background: var(--panel);
  border-bottom: 1px solid var(--line);
  font-size: 16px;
}

.bar a { color: var(--text); text-decoration: none; }
.bar a:hover, .bar a[aria-current="page"] { color: var(--mint); }
.bar .books { display: flex; flex-wrap: wrap; gap: 4px 16px; flex: 1; }
.bar .pdf { color: var(--accent); }

main {
  max-width: 760px;
  margin: 0 auto;
  padding: 24px 16px 48px;
}

.cover { text-align: center; padding-bottom: 24px; }

.cover img {
  width: 100%;
  height: auto;
  image-rendering: pixelated;
}

.cover h1 {
  margin: 24px 0 4px;
  font-size: 40px;
  line-height: 1.2;
  color: var(--mint);
}

.cover h1 .name { display: block; font-size: 24px; color: var(--text); }
.tagline { color: var(--dim); margin: 0 0 16px; }

.lines { display: grid; gap: 4px; margin: 0 auto 16px; max-width: 520px; }
.lines div { display: grid; grid-template-columns: 1fr 1fr; gap: 12px; }
.lines dt { color: var(--accent); text-align: right; }
.lines dd { margin: 0; color: var(--dim); text-align: left; }
.version { color: var(--dim); font-size: 8px; }

.toc {
  background: var(--panel);
  border-left: 3px solid var(--skull);
  padding: 12px 16px;
  margin-bottom: 16px;
}

.toc h2 { margin: 0 0 8px; color: var(--mint); font-size: 16px; }
.toc ol { list-style: none; margin: 0; padding: 0; columns: 2 220px; }
.toc li { margin: 4px 0; break-inside: avoid; }
.toc a { color: var(--text); text-decoration: none; }
.toc a:hover { color: var(--mint); }

.pill {
  display: inline-block;
  background: var(--accent);
  color: var(--black);
  padding: 2px 6px;
  font-size: 16px;
  line-height: 1;
  vertical-align: middle;
}

section { padding-top: 32px; scroll-margin-top: 48px; }

.chapter-head {
  display: flex;
  align-items: center;
  gap: 12px;
  padding-bottom: 8px;
  border-bottom: 2px solid var(--skull);
}

.chapter-head h2 { margin: 0; color: var(--mint); font-size: 32px; line-height: 1.1; }
h3 { color: var(--accent); font-size: 24px; margin: 28px 0 8px; scroll-margin-top: 48px; }

.lede { color: var(--mint-light); font-size: 18px; }
.dim { color: var(--dim); font-size: 15px; }
ul { padding-left: 20px; }
li { margin: 4px 0; }

.table { overflow-x: auto; margin: 12px 0 16px; }
table { width: 100%; border-collapse: collapse; font-size: 15px; }
th, td { text-align: left; vertical-align: top; padding: 6px 8px; border-bottom: 1px solid var(--line); }
th { background: var(--panel-hi); color: var(--mint); font-size: 16px; }
tbody tr:nth-child(odd) td { background: var(--panel); }
tbody tr:nth-child(even) td { background: var(--bg); }

pre {
  background: var(--panel);
  border-left: 3px solid var(--mint);
  color: var(--mint-light);
  padding: 10px 12px;
  overflow-x: auto;
  font: 13px/1.5 ui-monospace, Menlo, monospace;
}

figure { margin: 0; }

figure img {
  display: block;
  width: 100%;
  height: auto;
  border: 2px solid var(--line);
  background: var(--black);
  image-rendering: pixelated;
}

figcaption { color: var(--dim); font-size: 8px; text-align: center; margin-top: 6px; }
figure.big { margin: 16px 0; }

.screens {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 16px;
  margin: 16px 0;
}

@media (max-width: 560px) {
  /* Too narrow for the bar on one line: it scrolls away, the manuals on a line of their own. */
  .bar { position: static; }
  .bar .books { order: 3; flex-basis: 100%; }
  section, h3 { scroll-margin-top: 8px; }
  .screens { grid-template-columns: 1fr; }
  .chapter-head h2 { font-size: 24px; }
  .cover h1 { font-size: 32px; }
}

footer {
  text-align: center;
  color: var(--dim);
  padding: 24px 16px 40px;
  border-top: 1px solid var(--line);
}
"""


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

    SITE.mkdir(parents=True, exist_ok=True)
    (SITE / "manual.css").write_text(CSS)
    shutil.copyfile(font, SITE / "pixel.ttf")
    for book in BOOKS:
        blocks = book.story()
        build_pdf(book, blocks, version)
        build_html(book, blocks, version)


if __name__ == "__main__":
    sys.exit(main())
