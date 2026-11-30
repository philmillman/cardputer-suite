// The SD card page's rules (web/src/sd/sd-lib.js). Run from the repo's top folder:
//
//     node --test web/tests
import { test } from "node:test";
import assert from "node:assert/strict";

import {
  MIDI, SAMPLES, CARDS,
  asciiName, chartFileName, chartsInTree, chartProblem, chartSummary, parseCsv,
  sampleFolder, sampleSubfolder, isSoundFile, sampleFileName, freeSampleName, soundBounds, toPcm16, wavFile, prepareSamples,
  poolSeconds, poolBytesFor,
  checkUrl, catalogueCards, knownHashes, knownReadmes, cardOnCard,
  hasPanelText, readmeRawUrl, readmeFileName, cardMatches, sortCards, hex, sameBytes,
} from "../src/sd/sd-lib.js";

// ---- Names

test("asciiName keeps plain names and drops what FAT or the board can't show", () => {
  assert.equal(asciiName("Hologram Microcosm"), "Hologram Microcosm");
  assert.equal(asciiName("Fred's Lab Buzzzy!"), "Fred's Lab Buzzzy!");
  assert.equal(asciiName("Erica Synths PĒRKONS HD-01"), "Erica Synths PERKONS HD-01");
  assert.equal(asciiName("Flame Mäander"), "Flame Maander");
  assert.equal(asciiName("Sonicware LIVEN Ambient Ø"), "Sonicware LIVEN Ambient O");
  assert.equal(asciiName("a/b:c*d?"), "a-b-c-d-");
  assert.equal(asciiName("  ._hidden  name. "), "_hidden name");
  assert.equal(asciiName("日本"), "");
});

// ---- Bay Mud

test("chartFileName names charts as fetch_devices.py does", () => {
  assert.equal(chartFileName("Hologram/Microcosm.csv"), "Hologram Microcosm.csv");
  assert.equal(chartFileName("KORG/volca keys.csv"), "KORG volca keys.csv");
  assert.equal(chartFileName("Instruō/Seashell.csv"), "Instruo Seashell.csv");
});

test("chartsInTree keeps maker/device charts only, sorted", () => {
  const tree = { tree: [
    { type: "blob", path: "template.csv", size: 10 },
    { type: "blob", path: "README.md", size: 10 },
    { type: "tree", path: "KORG" },
    { type: "blob", path: "KORG/volca keys.csv", size: 2000 },
    { type: "blob", path: "Arturia/MicroFreak.csv", size: 9000 },
    { type: "blob", path: "Arturia/MicroFreak.triggers.csv", size: 100 },
    { type: "blob", path: ".github/tests/x.csv", size: 1 },
  ] };
  const charts = chartsInTree(tree);
  assert.deepEqual(charts.map((c) => c.file), ["Arturia MicroFreak.csv", "KORG volca keys.csv"]);
  assert.equal(charts[0].maker, "Arturia");
  assert.equal(charts[0].device, "MicroFreak");
  assert.equal(charts[0].size, 9000);
});

test("chartProblem holds charts to the board's limits", () => {
  assert.equal(chartProblem("Hologram Microcosm.csv", 3000), null);
  assert.equal(chartProblem("Hologram Microcosm.csv", null), null);
  assert.match(chartProblem("Big.csv", MIDI.maxChartBytes + 1), /16 KB/);
  assert.equal(chartProblem("x".repeat(47) + ".csv", 10), null);
  assert.match(chartProblem("x".repeat(48) + ".csv", 10), /47/);
});

test("parseCsv handles quotes, commas and line ends inside them", () => {
  assert.deepEqual(parseCsv('a,b\r\n"c,d","e ""f""\ng"\n'), [["a", "b"], ["c,d", 'e "f"\ng']]);
  assert.deepEqual(parseCsv("a,b"), [["a", "b"]]);
});

const HEAD = "manufacturer,device,section,parameter_name,parameter_description,cc_msb,cc_lsb," +
  "cc_min_value,cc_max_value,cc_default_value,nrpn_msb,nrpn_lsb,nrpn_min_value,nrpn_max_value," +
  "nrpn_default_value,orientation,notes,usage\n";
const row = (section, cc) => `M,D,${section},P${cc},,${cc},,0,127,,,,,,,0-based,,\n`;

test("chartSummary counts CCs and sections, and flags charts too big for the board", () => {
  const small = HEAD + row("A", 1) + row("A", 2) + row("B", 3) + "M,D,B,NRPN only,,,,,,,1,2,0,127,,,,\n";
  assert.deepEqual(chartSummary(small), { ccs: 3, sections: 2, problem: null });

  let many = HEAD;
  for (let i = 0; i < 161; i++) many += row("S" + (i % 10), i % 128);
  assert.match(chartSummary(many).problem, /161 CCs/);

  let sections = HEAD;
  for (let i = 0; i < 41; i++) sections += row("S" + i, i);
  assert.match(chartSummary(sections).problem, /41 sections/);

  assert.equal(chartSummary("a,b\n1,2\n").problem, "not a pencilresearch chart");
  assert.equal(chartSummary(HEAD).problem, "no CCs");
});

// ---- Sistra

test("sampleFolder cleans what's typed and keeps out of the recordings", () => {
  assert.equal(sampleFolder(""), "");
  assert.equal(sampleFolder(" drums / 909 "), "drums/909");
  assert.equal(sampleFolder("../../etc"), "etc");
  assert.equal(sampleFolder("\\a\\b\\"), "a/b");
  assert.equal(sampleFolder("rec/mine"), "imported/mine");
  assert.equal(sampleFolder("REC"), "imported");
});

test("isSoundFile takes sound files and leaves out the rest", () => {
  for (const name of ["kick.wav", "PAD.AIFF", "loop.flac", "vox.mp3", "a.b.m4a", "x.ogg"]) assert.ok(isSoundFile(name), name);
  for (const name of ["._kick.wav", ".DS_Store", "notes.txt", "cover.jpg", "wav", "kit.wav.zip"]) assert.ok(!isSoundFile(name), name);
});

test("sampleSubfolder puts a dropped folder's layout under the typed folder", () => {
  assert.equal(sampleSubfolder("chords/by_chord", "A"), "chords/by_chord/A");
  assert.equal(sampleSubfolder("", "kits/909"), "kits/909");
  assert.equal(sampleSubfolder("drums", ""), "drums");
  assert.equal(sampleSubfolder("", ""), "");
  assert.equal(sampleSubfolder("", "rec/old"), "imported/old");
  assert.equal(sampleSubfolder("mine", "Café/../x"), "mine/Cafe/x");
});

test("sampleFileName fits a project's path", () => {
  assert.equal(sampleFileName("Kick 01.aif"), "Kick 01.wav");
  assert.equal(sampleFileName("snare.WAV", "drums"), "snare.wav");
  assert.equal(sampleFileName("ü.mp3"), "u.wav");
  assert.equal(sampleFileName("日本.wav"), "sample.wav");
  const long = sampleFileName("x".repeat(100) + ".wav", "drums");
  assert.equal(("drums/" + long).length, SAMPLES.pathLength);
  assert.equal(sampleFileName("a.wav", "f".repeat(60)), "");
});

test("freeSampleName finds the next free name", () => {
  const taken = new Set(["kick.wav", "kick 2.wav"]);
  assert.equal(freeSampleName("snare.wav", "", taken), "snare.wav");
  assert.equal(freeSampleName("kick.wav", "", taken), "kick 3.wav");
  const full = "y".repeat(59) + ".wav";
  const name = freeSampleName(full, "", new Set([full]));
  assert.equal(name, "y".repeat(57) + " 2.wav");
  assert.ok(name.length <= SAMPLES.pathLength);
});

test("soundBounds trims silence, keeping a little before the attack", () => {
  const s = new Float32Array(1000);
  s.fill(0.5, 400, 600);
  assert.deepEqual(soundBounds(s, 1000, 0.002, 5), [395, 600]);
  assert.deepEqual(soundBounds(new Float32Array(10), 1000), [0, 0]);
});

test("toPcm16 rounds, clips, and dithers by at most one step", () => {
  const plain = toPcm16(new Float32Array([0, 1, -1, 2, -2, 0.5]), { dither: false });
  assert.deepEqual([...plain], [0, 32767, -32767, 32767, -32768, 16384]);
  let seed = 1;
  const random = () => ((seed = (seed * 16807) % 2147483647) / 2147483647);
  const dithered = toPcm16(new Float32Array(1000).fill(0.25), { random });
  for (const v of dithered) assert.ok(Math.abs(v - 8191.75) <= 1.25);
});

test("wavFile writes the header sistra::writeWavHeader does", () => {
  const bytes = wavFile(new Int16Array([1, -2, 32767]), 32000);
  const expected = [
    0x52, 0x49, 0x46, 0x46, 42, 0, 0, 0, 0x57, 0x41, 0x56, 0x45,  // RIFF, 36 + 6, WAVE
    0x66, 0x6d, 0x74, 0x20, 16, 0, 0, 0,                          // "fmt ", 16
    1, 0, 1, 0, 0x00, 0x7d, 0, 0, 0x00, 0xfa, 0, 0,                // PCM, mono, 32000, 64000
    2, 0, 16, 0,                                                   // block 2, 16 bits
    0x64, 0x61, 0x74, 0x61, 6, 0, 0, 0,                            // data, 6
    1, 0, 0xfe, 0xff, 0xff, 0x7f,
  ];
  assert.deepEqual([...bytes], expected);
});

test("prepareSamples trims, cuts to 60 seconds and normalises", () => {
  const rate = 100;
  const s = new Float32Array(rate * 70);
  s.fill(0.25, 100, rate * 65);
  const cut = prepareSamples(s, rate, { trim: true, cut: true });
  assert.equal(cut.samples.length, rate * 60);
  assert.ok(cut.long && cut.cut);
  const kept = prepareSamples(s, rate, { trim: true, cut: false });
  assert.ok(kept.long && !kept.cut);
  assert.equal(kept.samples.length, rate * 65 - 100 + 1);  // a sample kept before the attack
  const loud = prepareSamples(s, rate, { trim: false, cut: false, normalise: true });
  assert.ok(Math.abs(Math.max(...loud.samples) - 0.977) < 1e-6);
  assert.equal(loud.samples.length, s.length);
});

test("the pool holds about 109 seconds at 32kHz, 145 at 24kHz and 218 at 16kHz", () => {
  assert.equal(Math.round(poolSeconds(32000)), 109);
  assert.equal(Math.round(poolSeconds(24000)), 145);
  assert.equal(Math.round(poolSeconds(16000)), 218);
  assert.equal(poolBytesFor(1), 4096);
  assert.equal(poolBytesFor(2048), 4096);
  assert.equal(poolBytesFor(2049), 8192);
  // ADPCM: 132 bytes per 256 frames, so about four times as long.
  assert.equal(Math.round(poolSeconds(32000, true)), 423);
  assert.equal(poolBytesFor(32000, true), 20480);  // 16500 bytes, in whole 4KB sectors
});

// ---- Workshop

const SHA_A = "a".repeat(64);
const SHA_B = "B".repeat(64);
const catalogue = { cards: [
  { id: "00_Simple_MIDI", title: "Simple MIDI", release: "00 / 0.7.1", short_description: "USB MIDI",
    uf2_downloads: [{ name: "Simple MIDI", url: "https://raw.githubusercontent.com/x/a.uf2", sha256: SHA_A }] },
  { id: "01_Two", title: "Two", draft: true, uf2_downloads: [
    { name: "one", url: "https://raw.githubusercontent.com/x/b.uf2", sha256: SHA_B, flash_size: "16mb" },
    { name: "two", url: "http://raw.githubusercontent.com/x/c.uf2", sha256: "c".repeat(64) },
    { name: "three", url: "https://evil.example/d.uf2", sha256: "d".repeat(64) },
    { name: "four", url: "https://github.com/e.uf2", sha256: "nope" },
  ] },
  "junk",
] };

test("checkUrl only allows https from GitHub", () => {
  assert.equal(checkUrl("https://raw.githubusercontent.com/a/b.uf2"), null);
  assert.equal(checkUrl("https://github.com/a/b.uf2"), null);
  assert.equal(checkUrl("http://github.com/a/b.uf2"), "not https");
  assert.match(checkUrl("https://evil.example/a.uf2"), /not allowed/);
  assert.equal(checkUrl("not a url"), "bad url");
  assert.equal(checkUrl(undefined), "no url");
});

test("catalogueCards cleans the catalogue up", () => {
  const cards = catalogueCards(catalogue);
  assert.equal(cards.length, 2);
  const [one, two] = cards;
  assert.equal(one.title, "Simple MIDI");
  assert.equal(one.firmwares[0].problem, null);
  assert.ok(two.draft);
  assert.equal(two.firmwares[0].sha, "b".repeat(64));
  assert.ok(two.firmwares[0].big);
  assert.equal(two.firmwares[1].problem, "not https");
  assert.match(two.firmwares[2].problem, /not allowed/);
  assert.equal(two.firmwares[3].problem, "no valid sha256");
  assert.deepEqual(catalogueCards(null), []);
});

test("hasPanelText looks at controls, inputs, outputs, switch modes and LEDs", () => {
  assert.ok(!hasPanelText({}));
  assert.ok(!hasPanelText({ panel: { controls: {}, inputs: {}, outputs: {} }, switch_modes: {}, leds: [] }));
  // Spaces alone, and odd types, count as nothing.
  assert.ok(!hasPanelText({
    panel: { controls: { main: { label: "  ", description: "\n\t" } }, inputs: { cv_1: { label: 3 } }, outputs: ["x"] },
    switch_modes: { up: " ", tap: null },
    leds: [{ label: "" }, "LED0", null],
  }));
  assert.ok(!hasPanelText({ panel: "x", switch_modes: ["up"], leds: { a: { label: "L" } } }));
  assert.ok(!hasPanelText(null));
  assert.ok(hasPanelText({ panel: { controls: { main: { label: "Cutoff" } } } }));
  assert.ok(hasPanelText({ panel: { outputs: { pulse_1: { description: " gate " } } } }));
  assert.ok(hasPanelText({ switch_modes: { up: "", tap: "Reset" } }));
  assert.ok(hasPanelText({ leds: [{ label: "" }, { description: "Clock" }] }));
});

test("readmeRawUrl turns a GitHub page into its raw file", () => {
  const url = (u) => readmeRawUrl({ readme_url: u });
  assert.equal(url("https://github.com/Tom/Workshop/blob/3999/releases/83_Origami/README.md"),
    "https://raw.githubusercontent.com/Tom/Workshop/3999/releases/83_Origami/README.md");
  assert.equal(url("https://raw.githubusercontent.com/Tom/Workshop/3999/README.md"),
    "https://raw.githubusercontent.com/Tom/Workshop/3999/README.md");
  assert.equal(url("https://raw.githubusercontent.com/"), null);
  assert.equal(url("https://github.com/Tom/Workshop/tree/3999/README.md"), null);
  assert.equal(url("https://github.com/Tom/Workshop/blob/3999/"), null);
  assert.equal(url("https://github.com/Tom/Workshop/blob/3999"), null);
  assert.equal(url("https://github.com/Tom//blob/3999/README.md"), null);
  assert.equal(url("http://github.com/Tom/Workshop/blob/3999/README.md"), null);
  assert.equal(url("https://gitlab.com/Tom/Workshop/blob/3999/README.md"), null);
  assert.equal(url("https://github.com.evil.example/Tom/Workshop/blob/3999/README.md"), null);
  assert.equal(url("https://github.com/Tom/Workshop/blob/3999/READ ME.md"), null);
  assert.equal(url("https://github.com/Tom/Workshop/blob/3999/Café.md"), null);
  // "https://raw.githubusercontent.com/Tom/Workshop/3999/" is 52 characters.
  const long = "https://github.com/Tom/Workshop/blob/3999/" + "a".repeat(203);
  assert.equal(url(long).length, CARDS.readmeUrlMax);
  assert.equal(url(long + "a"), null);
  assert.equal(url(undefined), null);
  assert.equal(readmeRawUrl(null), null);
});

test("readmeFileName makes a short, safe name from the id", () => {
  const name = (id) => readmeFileName({ id });
  assert.equal(name("83_Origami"), "83_Origami.md");
  assert.equal(name("75_Turing Clouds!"), "75_Turing_Clouds_.md");
  assert.equal(name("a.b/c-d"), "a_b_c-d.md");
  assert.equal(name("é"), "__.md");  // each UTF-8 byte
  assert.equal(name("x".repeat(40)), "x".repeat(CARDS.readmeNameMax) + ".md");
  assert.equal(name(""), null);
  assert.equal(name(7), null);
});

test("catalogueCards gives a card with no panel text its README", () => {
  const blob = (id) => `https://github.com/o/r/blob/c0ffee/${id}/README.md`;
  const cards = catalogueCards({ cards: [
    { id: "83_Origami", readme_url: blob("83_Origami"), panel: { controls: { main: { label: " " } } } },
    { id: "01_Labelled", readme_url: blob("01_Labelled"), switch_modes: { up: "Run" } },
    { id: "02_Elsewhere", readme_url: "https://example.com/README.md" },
  ] });
  assert.deepEqual(cards[0].readme, { url: "https://raw.githubusercontent.com/o/r/c0ffee/83_Origami/README.md", file: "83_Origami.md" });
  assert.equal(cards[1].readme, null);
  assert.equal(cards[2].readme, null);
  assert.deepEqual(knownReadmes(cards), new Set(["83_origami.md"]));
  assert.equal(CARDS.readmeMaxBytes, 65536);
});

test("cardOnCard and knownHashes tell what the card has", () => {
  const cards = catalogueCards(catalogue);
  const known = knownHashes(cards);
  assert.ok(known.has(SHA_A) && known.has("b".repeat(64)) && !known.has("nope"));
  assert.equal(cardOnCard(cards[0], new Set()), "none");
  assert.equal(cardOnCard(cards[0], new Set([SHA_A])), "all");
  // Only the fetchable firmwares count: card two's other three can't be fetched.
  assert.equal(cardOnCard(cards[1], new Set(["b".repeat(64)])), "all");
});

test("cardMatches searches ids, titles and descriptions", () => {
  const [one] = catalogueCards(catalogue);
  assert.ok(cardMatches(one, ""));
  assert.ok(cardMatches(one, "simple"));
  assert.ok(cardMatches(one, "00_"));
  assert.ok(cardMatches(one, "usb midi"));
  assert.ok(!cardMatches(one, "reverb"));
});

test("hex and sameBytes", () => {
  assert.equal(hex(new Uint8Array([0, 15, 255]).buffer), "000fff");
  assert.ok(sameBytes(new Uint8Array([1, 2]), new Uint8Array([1, 2])));
  assert.ok(!sameBytes(new Uint8Array([1, 2]), new Uint8Array([1, 3])));
  assert.ok(!sameBytes(new Uint8Array([1]), null));
});

test("sortCards: A to Z without case by default, or newest first", () => {
  const cards = [
    { title: "zeta", updated: "2026-01-01" },
    { title: "Beta", updated: "2026-11-02" },
    { title: "alpha", updated: "" },
    { title: "Alpha", updated: "2026-11-02" },
  ];
  const titles = (list) => list.map((c) => c.title);
  assert.deepEqual(titles(sortCards(cards)), ["alpha", "Alpha", "Beta", "zeta"]);
  assert.deepEqual(titles(sortCards(cards, "updated")), ["Alpha", "Beta", "zeta", "alpha"]);
  assert.deepEqual(titles(cards), ["zeta", "Beta", "alpha", "Alpha"]);  // left alone
});

test("catalogueCards keeps the date a card was updated", () => {
  const [card, other] = catalogueCards({ cards: [
    { id: "a", metadata: { updated: "2026-11-02T10:00:00Z" } },
    { id: "b", metadata: { updated: "last week" } },
  ] });
  assert.equal(card.updated, "2026-11-02");
  assert.equal(other.updated, "");
});
