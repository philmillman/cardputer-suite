// The SD card page's rules, with no DOM or file system in them, so Node can test them
// (web/tests). sd.js does the clicking and the writing.
//
// Every limit here is the firmware's own; each says where it comes from.

// ---------------------------------------------------------------------------------------
// Names

// A plain-ASCII name that FAT and the firmware are happy with: accents dropped, characters
// FAT refuses or that don't survive the boards' fonts turned to "-", spaces squeezed.
export function asciiName(text) {
  let s = String(text).normalize("NFKD").replace(/[̀-ͯ]/g, "");
  s = s.replace(/[ØøÆæŒœßÐðÞþŁł]/g, (c) => ({
    Ø: "O", ø: "o", Æ: "AE", æ: "ae", Œ: "OE", œ: "oe", ß: "ss", Ð: "D", ð: "d",
    Þ: "Th", þ: "th", Ł: "L", ł: "l",
  })[c]);
  s = s.replace(/[^\x20-\x7e]/g, "");
  s = s.replace(/[\\/:*?"<>|]/g, "-");
  s = s.replace(/\s+/g, " ").trim();
  // FAT drops trailing dots and spaces, and a leading dot hides a file from every listing.
  s = s.replace(/[. ]+$/, "").replace(/^[. ]+/, "");
  return s;
}

// ---------------------------------------------------------------------------------------
// Bay Mud: LFO device charts, in /midi
// (firmware/components/ui/include/ui/device_store.h and device_map.h)

export const MIDI = {
  maxCharts: 32,        // FolderDeviceStore::kMaxDevices
  maxChartBytes: 16384, // FolderDeviceStore::kMaxFileBytes
  maxNameLength: 47,    // FolderDeviceStore::kNameLength, without ".csv"
  maxCcs: 160,          // DeviceMap::kMaxCcs
  maxSections: 40,      // DeviceMap::kMaxSections
};

export const PENCIL = {
  repo: "pencilresearch/midi",
  commitUrl: "https://api.github.com/repos/pencilresearch/midi/commits/main",
  treeUrl: (sha) => `https://api.github.com/repos/pencilresearch/midi/git/trees/${sha}?recursive=1`,
  rawUrl: (sha, path) =>
    `https://raw.githubusercontent.com/pencilresearch/midi/${sha}/` +
    path.split("/").map(encodeURIComponent).join("/"),
};

// "Hologram/Microcosm.csv" gives "Hologram Microcosm.csv", as fetch_devices.py names them.
export function chartFileName(path) {
  const parts = String(path).replace(/\.csv$/i, "").split("/");
  return asciiName(parts.join(" ")) + ".csv";
}

// The charts in a pencilresearch git tree: one per "Maker/Device.csv", leaving out the
// templates and the triggers files. Sorted by name.
export function chartsInTree(tree) {
  const out = [];
  for (const entry of (tree && tree.tree) || []) {
    if (entry.type !== "blob" || typeof entry.path !== "string") continue;
    const parts = entry.path.split("/");
    if (parts.length !== 2 || !/\.csv$/i.test(entry.path)) continue;
    if (/\.triggers\.csv$/i.test(entry.path) || parts[0].startsWith(".")) continue;
    out.push({
      path: entry.path,
      maker: parts[0],
      device: parts[1].replace(/\.csv$/i, ""),
      file: chartFileName(entry.path),
      size: typeof entry.size === "number" ? entry.size : null,
    });
  }
  out.sort((a, b) => a.file.localeCompare(b.file, "en", { sensitivity: "base" }));
  return out;
}

// Why a chart can't go on the card, from its name and size alone, or null.
export function chartProblem(file, size) {
  const name = String(file).replace(/\.csv$/i, "");
  if (!name) return "no name";
  if (name.length > MIDI.maxNameLength) return `name over ${MIDI.maxNameLength} characters`;
  if (size != null && size > MIDI.maxChartBytes) {
    return `${Math.ceil(size / 1024)} KB, over the board's 16 KB`;
  }
  return null;
}

// Splits CSV text into rows of fields, with quoted fields as RFC 4180 has them.
export function parseCsv(text) {
  const rows = [];
  let row = [];
  let field = "";
  let quoted = false;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (quoted) {
      if (c === '"') {
        if (text[i + 1] === '"') { field += '"'; i++; } else quoted = false;
      } else field += c;
    } else if (c === '"') quoted = true;
    else if (c === ",") { row.push(field); field = ""; }
    else if (c === "\n" || c === "\r") {
      if (c === "\r" && text[i + 1] === "\n") i++;
      row.push(field); rows.push(row); row = []; field = "";
    } else field += c;
  }
  if (field !== "" || row.length) { row.push(field); rows.push(row); }
  return rows.filter((r) => r.length > 1 || r[0] !== "");
}

// What the board would make of a chart: how many CCs and sections it has, and whether
// that's more than it holds. The board's own parser has the last word (it reports any
// problem at start-up); this catches the big ones before they're copied.
export function chartSummary(text) {
  const rows = parseCsv(String(text).replace(/^﻿/, ""));
  if (!rows.length) return { ccs: 0, sections: 0, problem: "empty" };
  const head = rows[0].map((h) => h.trim().toLowerCase());
  const cc = head.indexOf("cc_msb");
  const section = head.indexOf("section");
  if (cc < 0) return { ccs: 0, sections: 0, problem: "not a pencilresearch chart" };
  let ccs = 0;
  const sections = new Set();
  for (const r of rows.slice(1)) {
    const v = (r[cc] || "").trim();
    if (!/^\d+$/.test(v) || Number(v) > 127) continue;
    ccs++;
    sections.add(section >= 0 ? (r[section] || "").trim() : "");
  }
  let problem = null;
  if (!ccs) problem = "no CCs";
  else if (ccs > MIDI.maxCcs) problem = `${ccs} CCs, over the board's ${MIDI.maxCcs}`;
  else if (sections.size > MIDI.maxSections) {
    problem = `${sections.size} sections, over the board's ${MIDI.maxSections}`;
  }
  return { ccs, sections: sections.size, problem };
}

// ---------------------------------------------------------------------------------------
// Sistra: samples, in /samples
// (firmware/components/sistra/include/sistra/audio.h, import.h, docs/sistra.md)

export const SAMPLES = {
  folder: "samples",
  recordings: "rec",       // kRecordingsFolder: the board's own, never written here
  pathLength: 63,          // kPathLength (64) with its terminator
  maxSeconds: 60,          // kMaxSampleSeconds
  rates: [32000, 24000, 16000],  // kPoolRates' rates in Hz: what the Samples page loads at
  // The Samples page's ADP keeps a 32kHz sample as IMA ADPCM, in 256-frame blocks of 132
  // bytes (sistra/adpcm.h). The card's file is the same 16-bit WAV; the board codes it.
  adpcmBlockFrames: 256,
  adpcmBlockBytes: 132,
  poolBytes: 0x6b0000,     // the samples partition, partitions_sistra.csv
  poolReserved: 32 * 1024, // the two directories at its start
  sector: 4096,            // each sample starts on a sector
};

// The bytes `frames` frames take in the pool, 16-bit or, with `adpcm`, as ADPCM blocks.
function sampleBytes(frames, adpcm = false) {
  return adpcm
    ? Math.ceil(frames / SAMPLES.adpcmBlockFrames) * SAMPLES.adpcmBlockBytes
    : frames * 2;
}

// About how many seconds of sound the pool holds at `rate`, kept as ADPCM with `adpcm`.
export function poolSeconds(rate, adpcm = false) {
  return (SAMPLES.poolBytes - SAMPLES.poolReserved) / sampleBytes(rate, adpcm);
}

// How much of the pool a sample of `frames` frames takes: whole 4KB sectors.
export function poolBytesFor(frames, adpcm = false) {
  return Math.ceil(sampleBytes(frames, adpcm) / SAMPLES.sector) * SAMPLES.sector;
}

// A folder under /samples from what someone typed: each part ASCII-safe, no "." or "..",
// and never the recordings folder. "" is /samples itself.
export function sampleFolder(text) {
  const parts = String(text || "")
    .split(/[\\/]+/)
    .map(asciiName)
    .filter((p) => p && p !== "." && p !== "..");
  if (parts.length && parts[0].toLowerCase() === SAMPLES.recordings) parts[0] = "imported";
  return parts.join("/");
}

// Sound files the page offers to convert, by extension. Hidden files (macOS's "._" ones)
// are left out.
export const SOUND_EXTENSIONS = ["wav", "wave", "aif", "aiff", "aifc", "flac", "mp3", "ogg", "oga", "opus", "m4a", "aac", "caf"];

export function isSoundFile(name) {
  const s = String(name);
  if (s.startsWith(".")) return false;
  const dot = s.lastIndexOf(".");
  return dot > 0 && SOUND_EXTENSIONS.includes(s.slice(dot + 1).toLowerCase());
}

// The folder under /samples a file goes in: the folder typed on the page, then the folders
// it was in under whatever was dropped or chosen ("" for a loose file).
export function sampleSubfolder(target, sub) {
  return sampleFolder([target, sub].filter(Boolean).join("/"));
}

// The WAV name for a source file: its name without the extension, ASCII-safe, short
// enough that `folder/name.wav` fits a project's path. Empty when it can't fit at all.
export function sampleFileName(sourceName, folder = "") {
  let base = asciiName(String(sourceName).replace(/\.[^./\\]*$/, "")) || "sample";
  const room = SAMPLES.pathLength - (folder ? folder.length + 1 : 0) - ".wav".length;
  if (room < 1) return "";
  if (base.length > room) base = base.slice(0, room).replace(/[. ]+$/, "") || "s";
  return base + ".wav";
}

// `name` if it's free, else "name 2.wav", "name 3.wav"..., still fitting the path. `taken`
// is a Set of lower-case names already in the folder. Empty when none fits.
export function freeSampleName(name, folder, taken) {
  if (!taken.has(name.toLowerCase())) return name;
  const base = name.replace(/\.wav$/i, "");
  const room = SAMPLES.pathLength - (folder ? folder.length + 1 : 0) - ".wav".length;
  for (let n = 2; n < 1000; n++) {
    const tail = ` ${n}`;
    const candidate = base.slice(0, Math.max(0, room - tail.length)).replace(/[. ]+$/, "") + tail + ".wav";
    if (candidate.length - 4 > room) return "";
    if (!taken.has(candidate.toLowerCase())) return candidate;
  }
  return "";
}

// Where the sound starts and ends, leaving out silence (below `threshold`, about -54dB)
// at either end, with a few milliseconds kept before the first sound so its attack isn't
// cut. Returns [start, end), or [0, 0] for a file that's all silence.
export function soundBounds(samples, rate, threshold = 0.002, keepMs = 5) {
  let start = 0;
  let end = samples.length;
  while (start < end && Math.abs(samples[start]) < threshold) start++;
  if (start === end) return [0, 0];
  while (end > start && Math.abs(samples[end - 1]) < threshold) end--;
  start = Math.max(0, start - Math.round((rate * keepMs) / 1000));
  return [start, end];
}

export function peak(samples) {
  let p = 0;
  for (let i = 0; i < samples.length; i++) {
    const a = Math.abs(samples[i]);
    if (a > p) p = a;
  }
  return p;
}

// Floats in -1..1 to 16-bit, with triangular dither of one LSB, clipped. `random` is
// there so tests can make it repeatable.
export function toPcm16(samples, { dither = true, random = Math.random } = {}) {
  const out = new Int16Array(samples.length);
  for (let i = 0; i < samples.length; i++) {
    let v = samples[i] * 32767;
    if (dither) v += random() - random();
    v = Math.round(v);
    out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
  }
  return out;
}

// A whole 16-bit mono WAV, its 44-byte header laid out as sistra::writeWavHeader writes
// its recordings (firmware/components/sistra/src/wav.cpp).
export function wavFile(pcm, rate) {
  const data = pcm.length * 2;
  const bytes = new Uint8Array(44 + data);
  const v = new DataView(bytes.buffer);
  const tag = (at, s) => { for (let i = 0; i < 4; i++) bytes[at + i] = s.charCodeAt(i); };
  tag(0, "RIFF");
  v.setUint32(4, 36 + data, true);
  tag(8, "WAVE");
  tag(12, "fmt ");
  v.setUint32(16, 16, true);
  v.setUint16(20, 1, true);  // integer PCM
  v.setUint16(22, 1, true);  // mono
  v.setUint32(24, rate, true);
  v.setUint32(28, rate * 2, true);
  v.setUint16(32, 2, true);
  v.setUint16(34, 16, true);
  tag(36, "data");
  v.setUint32(40, data, true);
  for (let i = 0; i < pcm.length; i++) v.setInt16(44 + i * 2, pcm[i], true);
  return bytes;
}

// Everything done to one decoded sound before it's written: trimmed, cut to the longest
// a sample can be, normalised. Returns the new samples and what happened to them.
export function prepareSamples(samples, rate, { trim = true, cut = true, normalise = false } = {}) {
  let start = 0;
  let end = samples.length;
  if (trim) [start, end] = soundBounds(samples, rate);
  const max = SAMPLES.maxSeconds * rate;
  const long = end - start > max;
  if (long && cut) end = start + max;
  let out = samples.subarray(start, end);
  const p = peak(out);
  let gain = 1;
  if (normalise && p > 0) {
    gain = 0.977 / p;  // -0.2dB, so dither can't clip
    const scaled = new Float32Array(out.length);
    for (let i = 0; i < out.length; i++) scaled[i] = out[i] * gain;
    out = scaled;
  }
  return { samples: out, trimmed: samples.length - (end - start), long, cut: long && cut, gain, peak: p };
}

// ---------------------------------------------------------------------------------------
// Workshop: program cards, in /wscards (docs/cards.md, host/tools/fetch_cards.py)

export const CARDS = {
  catalogueUrl: "https://computer.musicthing.co.uk/cards.json",
  fingerprintsUrl: "https://computer.musicthing.co.uk/firmware-fingerprints.json",
  allowedHosts: ["raw.githubusercontent.com", "github.com"],
  // The README of a card the catalogue has no panel text for, which the board shows in
  // place of its panel controls: wscards/readme/<name>.md, at most 64KB.
  readmeFolder: "wscards/readme",
  readmeMaxBytes: 64 * 1024,
  readmeUrlMax: 255,
  readmeNameMax: 31,
};

const HEX64 = /^[0-9a-f]{64}$/i;

// Null when a firmware URL is fine to fetch, else why not. The catalogue is data off the
// network, so only https from the hosts the official firmwares live on.
export function checkUrl(url) {
  if (typeof url !== "string") return "no url";
  let parts;
  try { parts = new URL(url); } catch { return "bad url"; }
  if (parts.protocol !== "https:") return "not https";
  if (!CARDS.allowedHosts.includes(parts.hostname)) return `host ${parts.hostname} not allowed`;
  return null;
}

// A string with something in it besides spaces.
const hasText = (value) => typeof value === "string" && /[^ \t\n\r\v\f]/.test(value);
const isObject = (value) => !!value && typeof value === "object" && !Array.isArray(value);
const labelled = (item) => isObject(item) && (hasText(item.label) || hasText(item.description));

// True when the catalogue says anything about the card's panel: a label or description of
// a control, input, output or LED, or a switch mode. The same rule as the firmware's and
// fetch_cards.py's.
export function hasPanelText(card) {
  const panel = isObject(card) ? card.panel : null;
  if (isObject(panel)) {
    for (const section of ["controls", "inputs", "outputs"]) {
      if (isObject(panel[section]) && Object.values(panel[section]).some(labelled)) return true;
    }
  }
  if (isObject(card?.switch_modes) && Object.values(card.switch_modes).some(hasText)) return true;
  return Array.isArray(card?.leds) && card.leds.some(labelled);
}

// The raw.githubusercontent.com address of the card's README, or null. A
// github.com/<owner>/<repo>/blob/<ref>/<path> page becomes
// raw.githubusercontent.com/<owner>/<repo>/<ref>/<path>; a raw one is kept as it is.
export function readmeRawUrl(card) {
  const url = isObject(card) ? card.readme_url : null;
  if (typeof url !== "string") return null;
  const blob = "https://github.com/";
  const raw = "https://raw.githubusercontent.com/";
  let out;
  if (url.startsWith(raw) && url.length > raw.length) out = url;
  else if (url.startsWith(blob)) {
    const parts = url.slice(blob.length).split("/");
    const [owner, repo, kind, ref] = parts;
    const path = parts.slice(4).join("/");
    if (parts.length < 5 || kind !== "blob" || !owner || !repo || !ref || !path) return null;
    out = `${raw}${owner}/${repo}/${ref}/${path}`;
  } else return null;
  if (out.length > CARDS.readmeUrlMax || !/^[\x21-\x7e]+$/.test(out)) return null;
  return checkUrl(out) ? null : out;
}

// The README's file name, "<name>.md": the card's id with each byte outside A-Z a-z 0-9 _ -
// made "_", cut to 31 characters. Null for a card with no id.
export function readmeFileName(card) {
  const id = isObject(card) ? card.id : null;
  if (typeof id !== "string" || !id) return null;
  const bytes = new TextEncoder().encode(id);
  const name = Array.from(bytes, (b) => /[A-Za-z0-9_-]/.test(String.fromCharCode(b)) ? String.fromCharCode(b) : "_").join("");
  return name.slice(0, CARDS.readmeNameMax) + ".md";
}

// The catalogue's cards, each with its firmwares cleaned up: a lower-case sha256, why it
// can't be fetched (null if it can), and whether it needs 16MB of flash. `readme` is
// {url, file} for a card with no panel text whose README can be fetched, else null.
export function catalogueCards(catalogue) {
  const cards = catalogue && Array.isArray(catalogue.cards) ? catalogue.cards : [];
  const out = [];
  for (const card of cards) {
    if (!card || typeof card !== "object") continue;
    const firmwares = [];
    for (const fw of Array.isArray(card.uf2_downloads) ? card.uf2_downloads : []) {
      if (!fw || typeof fw !== "object") continue;
      const sha = typeof fw.sha256 === "string" && HEX64.test(fw.sha256) ? fw.sha256.toLowerCase() : null;
      firmwares.push({
        name: String(fw.name || "?"),
        url: fw.url,
        sha,
        big: String(fw.flash_size || "").toLowerCase() === "16mb",
        problem: sha ? checkUrl(fw.url) : "no valid sha256",
      });
    }
    out.push({
      id: String(card.id || ""),
      title: String(card.title || card.id || "?"),
      release: card.release ? String(card.release) : "",
      about: String(card.short_description || ""),
      updated: isoDate(card.metadata && card.metadata.updated),
      draft: !!card.draft,
      firmwares,
      readme: readmeFor(card),
    });
  }
  return out;
}

function readmeFor(card) {
  if (hasPanelText(card)) return null;
  const url = readmeRawUrl(card);
  const file = readmeFileName(card);
  return url && file ? { url, file } : null;
}

// The README file names the catalogue's cards want, lower case, to tell which on the card
// are stale.
export function knownReadmes(cards) {
  return new Set(cards.filter((c) => c.readme).map((c) => c.readme.file.toLowerCase()));
}

// Every firmware hash in the catalogue, to tell which files on the card are stale.
export function knownHashes(cards) {
  const known = new Set();
  for (const card of cards) for (const fw of card.firmwares) if (fw.sha) known.add(fw.sha);
  return known;
}

// "all" when every fetchable firmware of the card is in `have` (a Set of hashes on the
// card), "some" when only some are, "none" otherwise.
export function cardOnCard(card, have) {
  const shas = card.firmwares.filter((f) => f.sha && !f.problem).map((f) => f.sha);
  if (!shas.length) return "none";
  const n = shas.filter((s) => have.has(s)).length;
  return n === shas.length ? "all" : n ? "some" : "none";
}

// The YYYY-MM-DD a catalogue date starts with, or "" when it doesn't start with one.
function isoDate(value) {
  const m = /^\d{4}-\d{2}-\d{2}/.exec(String(value || ""));
  return m ? m[0] : "";
}

// The cards in the order the list shows them, as the board does: "title" A to Z without
// case, or "updated" newest first, by title within a day, with the undated last. A copy;
// the catalogue's own order (by card number) is left alone, and breaks ties.
export function sortCards(cards, by = "title") {
  const title = (a, b) => a.title.localeCompare(b.title, "en", { sensitivity: "base" });
  return cards
    .map((card, i) => ({ card, i }))
    .sort((a, b) =>
      (by === "updated" && (b.card.updated || "").localeCompare(a.card.updated || "")) ||
      title(a.card, b.card) || a.i - b.i)
    .map(({ card }) => card);
}

export function cardMatches(card, query) {
  const q = String(query || "").trim().toLowerCase();
  if (!q) return true;
  return `${card.id}\n${card.title}\n${card.about}`.toLowerCase().includes(q);
}

export function hex(buffer) {
  return Array.from(new Uint8Array(buffer), (b) => b.toString(16).padStart(2, "0")).join("");
}

export function sameBytes(a, b) {
  if (!a || !b || a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}
