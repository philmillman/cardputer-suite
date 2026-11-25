// The SD card page: writes what each firmware reads off the card, straight to a folder
// the person picks (the File System Access API, in Chrome and Edge). The rules are in
// sd-lib.js; this is the clicking and the files.
//
// The manuals load it too, each with only its own section (host/tools/make_manual.py takes
// the markup from this folder's index.html), so every section is optional.

import {
  MIDI, PENCIL, SAMPLES, CARDS,
  chartsInTree, chartProblem, chartSummary,
  sampleFolder, sampleSubfolder, sampleFileName, freeSampleName, isSoundFile, prepareSamples, toPcm16, wavFile,
  poolSeconds, poolBytesFor,
  catalogueCards, knownHashes, cardOnCard, cardMatches, hex, sameBytes,
} from "./sd-lib.js";

const $ = (id) => document.getElementById(id);
let root = null;  // the SD card's top folder

// The sections on this page.
const has = {
  midi: !!$("midi-bundle"),
  samples: !!$("samples-rows"),
  cards: !!$("cards-list"),
};

// The ready-made charts and the demos sit beside this script, wherever the page that
// loads it is.
const bundled = (path) => new URL(`midi/${path}`, import.meta.url).href;
const demoFile = (path) =>
  new URL(`demos/${path.split("/").map(encodeURIComponent).join("/")}`, import.meta.url).href;

// ---------------------------------------------------------------------------------------
// Files

// The folder at `path` under the card ("midi/devices"), made if `create`. Null if missing.
async function folder(path, create = false) {
  let dir = root;
  for (const part of path.split("/").filter(Boolean)) {
    try {
      dir = await dir.getDirectoryHandle(part, { create });
    } catch (error) {
      if (error.name === "NotFoundError" || error.name === "TypeMismatchError") return null;
      throw error;
    }
  }
  return dir;
}

// The files in a folder, by name, leaving out hidden ones (macOS's "._" files).
async function files(dir) {
  const out = new Map();
  if (!dir) return out;
  for await (const [name, handle] of dir.entries()) {
    if (handle.kind === "file" && !name.startsWith(".")) out.set(name, handle);
  }
  return out;
}

async function readBytes(dir, name) {
  try {
    const file = await (await dir.getFileHandle(name)).getFile();
    return new Uint8Array(await file.arrayBuffer());
  } catch (error) {
    if (error.name === "NotFoundError") return null;
    throw error;
  }
}

// createWritable() writes to a copy and swaps it in on close(), so a card pulled halfway
// never leaves half a file under the real name.
async function writeBytes(dir, name, bytes) {
  const handle = await dir.getFileHandle(name, { create: true });
  const out = await handle.createWritable();
  try {
    await out.write(bytes);
    await out.close();
  } catch (error) {
    await out.abort().catch(() => {});
    throw error;
  }
}

async function remove(dir, name) {
  try {
    await dir.removeEntry(name);
  } catch (error) {
    if (error.name !== "NotFoundError") throw error;
  }
}

async function fetchBytes(url) {
  const response = await fetch(url, { cache: "no-store" });
  if (!response.ok) throw new Error(`${response.status} ${response.statusText} from ${new URL(url).host}`);
  return new Uint8Array(await response.arrayBuffer());
}

async function fetchJson(url) {
  const response = await fetch(url, { cache: "no-store" });
  if (!response.ok) throw new Error(`${response.status} ${response.statusText} from ${new URL(url).host}`);
  return response.json();
}

async function sha256(bytes) {
  return hex(await crypto.subtle.digest("SHA-256", bytes));
}

// ---------------------------------------------------------------------------------------
// Bits of page

function el(tag, props = {}, ...children) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(props)) {
    if (key === "class") node.className = value;
    else if (key in node) node[key] = value;
    else node.setAttribute(key, value);
  }
  for (const child of children) if (child != null) node.append(child);
  return node;
}

function status(id, text, kind = "") {
  const box = $(id);
  box.textContent = text;
  box.className = "notice" + (kind ? " " + kind : "");
  box.hidden = !text;
}

function logger(id) {
  const box = $(id);
  return {
    clear() { box.textContent = ""; box.hidden = true; },
    line(text) { box.hidden = false; box.textContent += text + "\n"; box.scrollTop = box.scrollHeight; },
  };
}

function progress(id) {
  const bar = $(id);
  return {
    set(value) { bar.hidden = false; bar.value = value; },
    done() { bar.hidden = true; bar.value = 0; },
  };
}

const kb = (bytes) => bytes < 1e6 ? `${Math.max(1, Math.round(bytes / 1024))} KB` : `${(bytes / 1e6).toFixed(1)} MB`;
const plural = (n, word) => `${n} ${word}${n === 1 ? "" : "s"}`;
const seconds = (s) => s < 10 ? `${s.toFixed(2)}s` : `${s.toFixed(1)}s`;

// A row of a pick list: a checkbox, a name, and a line about it.
function pickRow({ name, meta, checked = false, disabled = false, tag = "", onChange }) {
  const box = el("input", { type: "checkbox", checked, disabled });
  if (onChange) box.addEventListener("change", () => onChange(box.checked));
  return el("label", { class: "pick" + (disabled ? " off" : "") },
    box,
    el("span", { class: "pick-name" }, name, tag ? el("span", { class: "tag" }, tag) : null),
    el("span", { class: "pick-meta" }, meta || ""));
}

// Runs `job` with the section's buttons off, so nothing writes twice at once.
let busy = false;
async function exclusive(job) {
  if (busy) return;
  busy = true;
  document.body.classList.add("busy");
  try {
    await job();
  } finally {
    busy = false;
    document.body.classList.remove("busy");
    refreshButtons();
  }
}

// ---------------------------------------------------------------------------------------
// 1. The card

async function pickCard() {
  let dir;
  try {
    dir = await window.showDirectoryPicker({ id: "cardputer-sd", mode: "readwrite" });
  } catch (error) {
    if (error.name !== "AbortError") status("card-status", `Couldn't open it: ${error.message}`, "error");
    return;
  }
  if ((await dir.requestPermission({ mode: "readwrite" })) !== "granted") {
    status("card-status", "The page needs to be allowed to edit the card.", "error");
    return;
  }
  root = dir;
  document.body.classList.add("has-card");
  const lower = dir.name.toLowerCase();
  const inside = ["midi", "devices", "setups", "samples", "wscards", "uf2", "sistra", "profiles"];
  const warning = inside.includes(lower)
    ? ` That looks like a folder on the card, not the card itself; choose its top folder.` : "";
  status("card-status", `Writing to "${dir.name}".` + warning, warning ? "error" : "ok");
  await Promise.all([
    has.midi && midiScan(),
    has.samples && samplesScan(),
    has.cards && cardsScan(),
  ]);
  refreshButtons();
}

// ---------------------------------------------------------------------------------------
// 2. Bay Mud's device charts

const midi = {
  onCard: new Map(),   // file name -> {size}
  setups: new Set(),   // setups file names on the card
  bundle: [],          // [{file, size, setups}] from midi/index.json, beside this page
  bundlePicked: new Set(),
  more: [],            // the pencilresearch charts
  morePicked: new Set(),
  commit: "",
  defaulted: false,
};
const midiLog = logger("midi-log");
const midiBar = progress("midi-progress");

async function midiScan() {
  midi.onCard.clear();
  midi.setups.clear();
  for (const [name, handle] of await files(await folder("midi/devices"))) {
    if (/\.csv$/i.test(name)) midi.onCard.set(name, { size: (await handle.getFile()).size });
  }
  for (const name of (await files(await folder("midi/setups"))).keys()) midi.setups.add(name);
  midiRender();
}

function midiFree() {
  return MIDI.maxCharts - midi.onCard.size;
}

// How many of the picked charts are new to the card, so count against the 32.
function midiNewPicks() {
  const names = new Set();
  for (const f of midi.bundlePicked) if (!midi.onCard.has(f)) names.add(f);
  for (const p of midi.morePicked) {
    const c = midi.more.find((m) => m.path === p);
    if (c && !midi.onCard.has(c.file)) names.add(c.file);
  }
  return names.size;
}

function midiRender() {
  if (!root) return;
  // The first time there's both a card and the list: tick the ready-made charts the card
  // doesn't have, as far as there's room.
  if (!midi.defaulted && midi.bundle.length) {
    midi.defaulted = true;
    let room = midiFree();
    for (const item of midi.bundle) {
      if (room > 0 && !midi.onCard.has(item.file)) { midi.bundlePicked.add(item.file); room--; }
    }
  }
  const n = midi.onCard.size;
  const over = n > MIDI.maxCharts;
  status("midi-status",
    n ? `${n} of ${MIDI.maxCharts} charts on the card.` + (over ? " The board only reads the first 32, in name order." : "")
      : "No charts on the card yet.",
    over ? "error" : "");

  const list = $("midi-on-card");
  list.replaceChildren();
  list.hidden = !n;
  for (const [file, info] of [...midi.onCard].sort((a, b) => a[0].localeCompare(b[0]))) {
    const base = file.replace(/\.csv$/i, "");
    const button = el("button", { type: "button", class: "quiet small", textContent: "Remove" });
    button.addEventListener("click", () => exclusive(() => midiRemove(file)));
    list.append(el("div", { class: "pick" },
      el("span", { class: "pick-name" }, base, midi.setups.has(base + ".txt") ? el("span", { class: "tag" }, "setups") : null),
      el("span", { class: "pick-meta" }, kb(info.size)),
      button));
  }

  const room = midiFree() - midiNewPicks();
  const bundle = $("midi-bundle");
  bundle.replaceChildren();
  for (const item of midi.bundle) {
    const there = midi.onCard.has(item.file);
    const picked = midi.bundlePicked.has(item.file);
    bundle.append(pickRow({
      name: item.file.replace(/\.csv$/i, ""),
      meta: [kb(item.size), item.setups ? "with setups" : ""].filter(Boolean).join(", "),
      tag: there ? "on the card" : "",
      checked: picked,
      disabled: !picked && !there && room <= 0,
      onChange: (on) => { on ? midi.bundlePicked.add(item.file) : midi.bundlePicked.delete(item.file); midiRender(); },
    }));
  }
  midiRenderMore(room);
  refreshButtons();
}

function midiRenderMore(room = midiFree() - midiNewPicks()) {
  if (!midi.more.length) return;
  const query = $("midi-search").value.trim().toLowerCase();
  const list = $("midi-more-list");
  list.replaceChildren();
  let shown = 0;
  for (const c of midi.more) {
    const picked = midi.morePicked.has(c.path);
    if (query && !`${c.maker} ${c.device}`.toLowerCase().includes(query) && !picked) continue;
    if (++shown > 300) {
      list.append(el("p", { class: "dim" }, "More match; search to narrow the list."));
      break;
    }
    const there = midi.onCard.has(c.file);
    const problem = chartProblem(c.file, c.size);
    list.append(pickRow({
      name: `${c.maker} ${c.device}`,
      meta: problem || (c.size != null ? kb(c.size) : ""),
      tag: there ? "on the card" : "",
      checked: picked,
      disabled: !picked && (!!problem || (!there && room <= 0)),
      onChange: (on) => { on ? midi.morePicked.add(c.path) : midi.morePicked.delete(c.path); midiRender(); },
    }));
  }
  if (!shown) list.append(el("p", { class: "dim" }, "Nothing matches."));
}

async function midiLoadBundle() {
  try {
    midi.bundle = (await fetchJson(bundled("index.json"))).charts;
  } catch {
    midi.bundle = [];
    $("midi-bundle").replaceChildren(el("p", { class: "dim" }, "The ready-made charts aren't on this copy of the page."));
    return;
  }
  midiRender();
}

async function midiLoadMore() {
  await exclusive(async () => {
    $("midi-more-load").disabled = true;
    try {
      const commit = await fetchJson(PENCIL.commitUrl);
      midi.commit = commit.sha;
      midi.more = chartsInTree(await fetchJson(PENCIL.treeUrl(midi.commit)));
    } catch (error) {
      $("midi-more-load").disabled = false;
      midiLog.line(`Couldn't get the list from GitHub: ${error.message}`);
      return;
    }
    $("midi-more-load").hidden = true;
    $("midi-more").hidden = false;
    midiRender();
  });
}

// Writes the licence and the readme beside the charts, as the repo's midi/ has them.
async function midiWriteLicence(dir) {
  for (const name of ["LICENSE.txt", "README.txt"]) {
    const bytes = await fetchBytes(bundled(name)).catch(() => null);
    if (bytes && !sameBytes(bytes, await readBytes(dir, name))) await writeBytes(dir, name, bytes);
  }
}

async function midiCopyBundle() {
  await exclusive(async () => {
    midiLog.clear();
    const picked = midi.bundle.filter((b) => midi.bundlePicked.has(b.file));
    const base = await folder("midi", true);
    const devices = await folder("midi/devices", true);
    const setups = await folder("midi/setups", true);
    let done = 0;
    for (const item of picked) {
      midiBar.set(done / picked.length);
      try {
        const chart = await fetchBytes(bundled(`devices/${encodeURIComponent(item.file)}`));
        const same = sameBytes(chart, await readBytes(devices, item.file));
        if (!same) await writeBytes(devices, item.file, chart);
        let note = same ? "already there" : "copied";
        if (item.setups) {
          const name = item.file.replace(/\.csv$/i, ".txt");
          const text = await fetchBytes(bundled(`setups/${encodeURIComponent(name)}`));
          if (!sameBytes(text, await readBytes(setups, name))) {
            await writeBytes(setups, name, text);
            note += ", setups copied";
          }
        }
        midiLog.line(`${item.file}: ${note}`);
      } catch (error) {
        midiLog.line(`${item.file}: FAILED (${error.message})`);
      }
      done++;
    }
    await midiWriteLicence(base);
    midiBar.done();
    midi.bundlePicked.clear();
    midiLog.line("Done. LFO mode reads the charts at start-up.");
    await midiScan();
  });
}

async function midiCopyMore() {
  await exclusive(async () => {
    midiLog.clear();
    const picked = midi.more.filter((c) => midi.morePicked.has(c.path));
    const base = await folder("midi", true);
    const devices = await folder("midi/devices", true);
    let done = 0;
    for (const c of picked) {
      midiBar.set(done / picked.length);
      try {
        const bytes = await fetchBytes(PENCIL.rawUrl(midi.commit, c.path));
        const problem = chartProblem(c.file, bytes.length) ||
          chartSummary(new TextDecoder().decode(bytes)).problem;
        if (problem) {
          midiLog.line(`${c.file}: skipped (${problem})`);
        } else if (sameBytes(bytes, await readBytes(devices, c.file))) {
          midiLog.line(`${c.file}: already there`);
        } else {
          await writeBytes(devices, c.file, bytes);
          const s = chartSummary(new TextDecoder().decode(bytes));
          midiLog.line(`${c.file}: copied, ${plural(s.ccs, "CC")} in ${plural(s.sections, "section")}`);
        }
      } catch (error) {
        midiLog.line(`${c.file}: FAILED (${error.message})`);
      }
      done++;
    }
    await midiWriteLicence(base);
    midiBar.done();
    midi.morePicked.clear();
    midiLog.line(`Done. From pencilresearch/midi at ${midi.commit.slice(0, 7)}, CC BY-SA 4.0.`);
    await midiScan();
  });
}

async function midiRemove(file) {
  if (!confirm(`Remove ${file} from the card? Its setups go with it.`)) return;
  await remove(await folder("midi/devices"), file);
  const setups = await folder("midi/setups");
  if (setups) await remove(setups, file.replace(/\.csv$/i, ".txt"));
  await midiScan();
}

// ---------------------------------------------------------------------------------------
// The demo projects: files from demos/ beside this script (web/build.py lists them in its
// index.json, by firmware), copied to the same paths on the card.

async function copyDemo(which, statusId) {
  await exclusive(async () => {
    status(statusId, "Copying...");
    try {
      const index = await fetchJson(demoFile("index.json"));
      const paths = index[which] || [];
      if (!paths.length) throw new Error("this copy of the page has no demo");
      let copied = 0;
      for (const path of paths) {
        const parts = path.split("/");
        const name = parts.pop();
        const bytes = await fetchBytes(demoFile(path));
        const dir = await folder(parts.join("/"), true);
        if (!sameBytes(bytes, await readBytes(dir, name))) {
          await writeBytes(dir, name, bytes);
          copied++;
        }
      }
      status(statusId, copied ? `Copied ${plural(copied, "file")}.` : "It's on the card already.", "ok");
    } catch (error) {
      status(statusId, `Couldn't copy it: ${error.message}`, "error");
    }
    if (which === "sistra" && has.samples) await samplesScan();
  });
}

// ---------------------------------------------------------------------------------------
// 3. Sistra's samples

const samples = {
  queue: [],    // [{file, sub, row, state, folder, name}]
  onCard: 0,
};
const kMaxFiles = 2000;  // in one drop, so a dropped home folder doesn't hang the page
const kMaxDepth = 8;
const samplesBar = progress("samples-progress");

// The rate to write at, in Hz. "adpcm" writes 32kHz, for the board to keep as ADPCM.
function sampleRate() {
  const value = document.querySelector('input[name="rate"]:checked').value;
  return value === "adpcm" ? 32000 : Number(value);
}

function keptAsAdpcm() {
  return document.querySelector('input[name="rate"]:checked').value === "adpcm";
}

async function countWavs(dir, depth = 0) {
  if (!dir || depth > 4) return 0;
  let n = 0;
  for await (const [name, handle] of dir.entries()) {
    if (name.startsWith(".")) continue;
    if (handle.kind === "file") n += /\.wav$/i.test(name) ? 1 : 0;
    else n += await countWavs(handle, depth + 1);
  }
  return n;
}

async function samplesScan() {
  samples.onCard = await countWavs(await folder(SAMPLES.folder));
  status("samples-status",
    samples.onCard ? `${plural(samples.onCard, "WAV")} in /samples on the card.` : "No samples on the card yet.");
}

// Adds files to the list: [{file, sub}], where `sub` is the folders the file was in under
// what was dropped or chosen. Anything that isn't a sound file is left out and counted.
function samplesAdd(items) {
  let skipped = 0;
  const sorted = [...items].sort((a, b) =>
    `${a.sub}/${a.file.name}`.localeCompare(`${b.sub}/${b.file.name}`, "en", { numeric: true }));
  for (const { file, sub } of sorted) {
    if (!isSoundFile(file.name)) { skipped++; continue; }
    if (samples.queue.some((q) => q.state === "waiting" && q.sub === sub &&
                                  q.file.name === file.name && q.file.size === file.size)) continue;
    const row = el("tr", {},
      el("td", {}, sub ? `${sub}/${file.name}` : file.name),
      el("td", { class: "m-out" }, ""),
      el("td", { class: "m-len" }, kb(file.size)),
      el("td", { class: "m-state dim" }, "waiting"));
    samples.queue.push({ file, sub, row, state: "waiting", frames: 0 });
    $("samples-rows").append(row);
  }
  const note = $("samples-skipped");
  note.hidden = !skipped;
  note.textContent = `Left out ${plural(skipped, "file")} that ${skipped === 1 ? "isn't a sound file" : "aren't sound files"}.`;
  $("samples-table").hidden = !samples.queue.length;
  $("samples-clear").hidden = !samples.queue.length;
  samplesNames();
  refreshButtons();
}

// Everything in a dropped file or folder, through the drag-and-drop entries API, which
// sees inside folders. `sub` is the folders above it, from the dropped one down.
async function walkEntry(entry, sub, out, depth = 0) {
  if (out.length >= kMaxFiles || entry.name.startsWith(".")) return;
  if (entry.isFile) {
    const file = await new Promise((resolve, reject) => entry.file(resolve, reject)).catch(() => null);
    if (file) out.push({ file, sub });
    return;
  }
  if (!entry.isDirectory || depth >= kMaxDepth) return;
  const inner = [sub, entry.name].filter(Boolean).join("/");
  const reader = entry.createReader();
  // readEntries gives a batch at a time, and an empty one at the end.
  for (;;) {
    const batch = await new Promise((resolve, reject) => reader.readEntries(resolve, reject)).catch(() => []);
    if (!batch.length) break;
    for (const child of batch) await walkEntry(child, inner, out, depth + 1);
  }
}

// The folder each file goes in and the name it'll get, shown before anything's written.
function samplesNames() {
  const target = sampleFolder($("samples-folder").value);
  const taken = new Map();  // folder -> lower-case names
  for (const q of samples.queue) {
    if (q.state !== "waiting") continue;
    const dir = sampleSubfolder(target, q.sub);
    if (!taken.has(dir)) taken.set(dir, new Set());
    const names = taken.get(dir);
    let name = sampleFileName(q.file.name, dir);
    if (name && names.has(name.toLowerCase())) name = freeSampleName(name, dir, names);
    if (name) names.add(name.toLowerCase());
    q.folder = dir;
    q.name = name;
    q.row.querySelector(".m-out").textContent = name ? `/samples/${dir ? dir + "/" : ""}${name}` : "path too long";
  }
}

function samplesTotal() {
  const rate = sampleRate();
  const adpcm = keptAsAdpcm();
  const done = samples.queue.filter((q) => q.state === "copied" && q.rate === rate);
  if (!done.length) { $("samples-total").hidden = true; return; }
  const bytes = done.reduce((sum, q) => sum + poolBytesFor(q.frames, adpcm), 0);
  const secs = done.reduce((sum, q) => sum + q.frames / rate, 0);
  const capacity = SAMPLES.poolBytes - SAMPLES.poolReserved;
  const share = Math.round((100 * bytes) / capacity);
  const kept = adpcm ? "ADPCM" : `${rate / 1000}kHz`;
  const key = adpcm ? "ADP" : `${rate / 1000}k`;
  $("samples-total").hidden = false;
  $("samples-total").textContent =
    `${done.length === 1 ? "This one comes" : `These ${done.length} come`} to ${seconds(secs)}, ${share}% of the pool as ${kept} ` +
    `(about ${Math.round(poolSeconds(rate, adpcm))}s). The pool only holds the samples a project uses, ` +
    `so the card can have far more. Load them with the Samples page at ${key} (q).`;
}

// Decodes one file, resampled by the browser to `rate`, and mixed to mono by averaging
// its channels, as the board does.
async function decode(file, rate) {
  const context = new OfflineAudioContext(1, 1, rate);
  const buffer = await context.decodeAudioData(await file.arrayBuffer());
  const mono = new Float32Array(buffer.length);
  for (let c = 0; c < buffer.numberOfChannels; c++) {
    const data = buffer.getChannelData(c);
    for (let i = 0; i < mono.length; i++) mono[i] += data[i];
  }
  if (buffer.numberOfChannels > 1) {
    const k = 1 / buffer.numberOfChannels;
    for (let i = 0; i < mono.length; i++) mono[i] *= k;
  }
  return { mono, sourceSeconds: buffer.duration };
}

async function samplesCopy() {
  await exclusive(async () => {
    const rate = sampleRate();
    const folderPath = sampleFolder($("samples-folder").value);
    $("samples-folder").value = folderPath;
    samplesNames();
    const options = {
      trim: $("opt-trim").checked,
      normalise: $("opt-normalise").checked,
      cut: $("opt-cut").checked,
    };
    const replace = $("opt-replace").checked;
    // Each folder's handle and the names already in it, made and read when first needed.
    const folders = new Map();
    const open = async (path) => {
      if (!folders.has(path)) {
        const dir = await folder([SAMPLES.folder, path].filter(Boolean).join("/"), true);
        folders.set(path, { dir, existing: new Set([...(await files(dir)).keys()].map((n) => n.toLowerCase())) });
      }
      return folders.get(path);
    };
    const waiting = samples.queue.filter((q) => q.state === "waiting");
    let done = 0;
    for (const q of waiting) {
      samplesBar.set(done++ / waiting.length);
      const stateCell = q.row.querySelector(".m-state");
      const set = (state, text, kind = "") => {
        q.state = state;
        stateCell.textContent = text;
        stateCell.className = "m-state " + kind;
      };
      try {
        let name = q.name;
        if (!name) { set("skipped", "path too long for a project", "bad"); continue; }
        const { dir, existing } = await open(q.folder);
        if (existing.has(name.toLowerCase()) && !replace) {
          name = freeSampleName(name, q.folder, existing);
          if (!name) { set("skipped", "no free name", "bad"); continue; }
        }
        set("working", "converting");
        const { mono } = await decode(q.file, rate);
        const prepared = prepareSamples(mono, rate, options);
        if (!prepared.samples.length) { set("skipped", "nothing but silence", "bad"); continue; }
        const bytes = wavFile(toPcm16(prepared.samples), rate);
        await writeBytes(dir, name, bytes);
        existing.add(name.toLowerCase());
        q.frames = prepared.samples.length;
        q.rate = rate;
        q.row.querySelector(".m-out").textContent = `/samples/${q.folder ? q.folder + "/" : ""}${name}`;
        q.row.querySelector(".m-len").textContent = seconds(q.frames / rate);
        const notes = [];
        if (prepared.cut) notes.push("cut to 60s");
        else if (prepared.long) notes.push("over 60s: the board won't load it");
        if (prepared.gain > 1.01) notes.push(`+${(20 * Math.log10(prepared.gain)).toFixed(1)}dB`);
        set("copied", notes.length ? `copied, ${notes.join(", ")}` : "copied", prepared.long && !prepared.cut ? "bad" : "good");
      } catch (error) {
        set("failed", `couldn't read it: ${error.message || error.name}`, "bad");
      }
    }
    samplesBar.done();
    samplesTotal();
    await samplesScan();
  });
}

function samplesClear() {
  samples.queue = [];
  $("samples-rows").replaceChildren();
  $("samples-table").hidden = true;
  $("samples-clear").hidden = true;
  $("samples-total").hidden = true;
  $("samples-skipped").hidden = true;
  refreshButtons();
}

// ---------------------------------------------------------------------------------------
// 4. Workshop's cards

const cards = {
  list: null,         // from catalogueCards()
  bytes: null,        // cards.json as downloaded
  printBytes: null,   // firmware-fingerprints.json as downloaded
  have: new Set(),    // hashes with a .uf2 on the card
  stale: [],          // .uf2 files on the card the catalogue doesn't know
  picked: new Set(),  // card ids
};
const cardsLog = logger("cards-log");
const cardsBar = progress("cards-progress");

async function cardsScan() {
  cards.have.clear();
  const uf2 = await folder("wscards/uf2");
  const names = [...(await files(uf2)).keys()].filter((n) => /^[0-9a-f]{64}\.uf2$/i.test(n));
  for (const name of names) cards.have.add(name.slice(0, 64).toLowerCase());
  const catalogue = await folder("wscards").then((d) => d && readBytes(d, "cards.json")).catch(() => null);
  status("cards-status",
    catalogue ? `The card has the catalogue and ${plural(names.length, "firmware")}.`
              : names.length ? `The card has ${plural(names.length, "firmware")}, and no catalogue.` : "No cards on the SD card yet.");
  if (cards.list) cardsRender();
}

async function cardsLoad() {
  await exclusive(async () => {
    $("cards-load").disabled = true;
    try {
      cards.bytes = await fetchBytes(CARDS.catalogueUrl);
      cards.printBytes = await fetchBytes(CARDS.fingerprintsUrl);
      cards.list = catalogueCards(JSON.parse(new TextDecoder().decode(cards.bytes)));
      JSON.parse(new TextDecoder().decode(cards.printBytes));
    } catch (error) {
      $("cards-load").disabled = false;
      cardsLog.line(`Couldn't get the catalogue: ${error.message}`);
      return;
    }
    $("cards-load").hidden = true;
    $("cards-picker").hidden = false;
    cardsRender();
  });
}

function cardsRender() {
  if (!cards.list) return;
  const known = knownHashes(cards.list);
  cards.stale = [...cards.have].filter((s) => !known.has(s));
  const prune = $("cards-prune");
  prune.hidden = !cards.stale.length;
  prune.textContent = `Remove ${plural(cards.stale.length, "firmware")} no longer in the catalogue`;

  const query = $("cards-search").value;
  const show = document.querySelector('input[name="cards-show"]:checked').value;
  const skipBig = $("cards-skip-16mb").checked;
  const list = $("cards-list");
  list.replaceChildren();
  let shown = 0;
  for (const card of cards.list) {
    const on = cardOnCard(card, cards.have);
    if (show === "on" && on === "none") continue;
    if (show === "off" && on === "all") continue;
    if (!cardMatches(card, query) && !cards.picked.has(card.id)) continue;
    shown++;
    const usable = card.firmwares.filter((f) => !f.problem && !(skipBig && f.big));
    const tags = [on === "all" ? "on the card" : on === "some" ? "partly on the card" : "", card.draft ? "draft" : ""]
      .filter(Boolean).join(", ");
    const meta = [card.release, card.about].filter(Boolean).join(" · ") +
      (card.firmwares.some((f) => f.big) ? " · needs a 16MB card" : "") +
      (!usable.length ? " · nothing to fetch" : "");
    const row = pickRow({
      name: card.title,
      meta,
      tag: tags,
      checked: cards.picked.has(card.id),
      disabled: !usable.length && !cards.picked.has(card.id),
      onChange: (checked) => { checked ? cards.picked.add(card.id) : cards.picked.delete(card.id); refreshButtons(); },
    });
    if (on !== "none") {
      const button = el("button", { type: "button", class: "quiet small", textContent: "Remove" });
      button.addEventListener("click", (event) => { event.preventDefault(); exclusive(() => cardsRemove(card)); });
      row.append(button);
    }
    list.append(row);
  }
  if (!shown) list.append(el("p", { class: "dim" }, "Nothing matches."));
  refreshButtons();
}

async function cardsCopy() {
  await exclusive(async () => {
    cardsLog.clear();
    const base = await folder("wscards", true);
    const uf2 = await folder("wscards/uf2", true);
    await folder("wscards/local", true);

    // The catalogue, and the board's index of it, which it rebuilds when cards.json changes.
    const changed = !sameBytes(cards.bytes, await readBytes(base, "cards.json"));
    if (changed) {
      await writeBytes(base, "cards.json", cards.bytes);
      await remove(base, "index.txt");
    }
    if (!sameBytes(cards.printBytes, await readBytes(base, "fingerprints.json"))) {
      await writeBytes(base, "fingerprints.json", cards.printBytes);
    }
    cardsLog.line(`cards.json: ${kb(cards.bytes.length)}, ${changed ? "copied" : "unchanged"}`);

    const skipBig = $("cards-skip-16mb").checked;
    const jobs = [];
    const seen = new Set();
    for (const card of cards.list.filter((c) => cards.picked.has(c.id))) {
      for (const fw of card.firmwares) {
        const label = `${card.title} / ${fw.name}`;
        if (fw.problem) { cardsLog.line(`${label}: skipped (${fw.problem})`); continue; }
        if (skipBig && fw.big) { cardsLog.line(`${label}: skipped (16MB)`); continue; }
        if (seen.has(fw.sha)) continue;
        seen.add(fw.sha);
        jobs.push({ label, fw });
      }
    }
    let ok = 0, there = 0, failed = 0, bytes = 0;
    for (let i = 0; i < jobs.length; i++) {
      const { label, fw } = jobs[i];
      cardsBar.set(i / jobs.length);
      const name = `${fw.sha}.uf2`;
      try {
        const current = await readBytes(uf2, name);
        if (current && (await sha256(current)) === fw.sha) {
          there++;
          cardsLog.line(`${label}: already there`);
          continue;
        }
        const data = await fetchBytes(fw.url);
        if ((await sha256(data)) !== fw.sha) {
          failed++;
          cardsLog.line(`${label}: FAILED (the hash doesn't match the catalogue)`);
          continue;
        }
        await writeBytes(uf2, name, data);
        ok++;
        bytes += data.length;
        cardsLog.line(`${label}: ${kb(data.length)}, copied`);
      } catch (error) {
        failed++;
        cardsLog.line(`${label}: FAILED (${error.message})`);
      }
    }
    cardsBar.done();
    cardsLog.line(`Copied ${ok}${ok ? ` (${kb(bytes)})` : ""}, already there ${there}, failed ${failed}.` +
      (changed ? " The board reads the new catalogue at its next start." : ""));
    cards.picked.clear();
    await cardsScan();
  });
}

async function cardsRemove(card) {
  if (!confirm(`Remove ${card.title}'s firmware from the SD card?`)) return;
  const uf2 = await folder("wscards/uf2");
  // A firmware another card on the card shares stays.
  const keep = new Set();
  for (const other of cards.list) {
    if (other === card || cardOnCard(other, cards.have) === "none") continue;
    for (const fw of other.firmwares) if (fw.sha) keep.add(fw.sha);
  }
  for (const fw of card.firmwares) if (fw.sha && !keep.has(fw.sha)) await remove(uf2, `${fw.sha}.uf2`);
  await cardsScan();
}

async function cardsPrune() {
  if (!confirm(`Remove ${cards.stale.length} firmware file(s) the catalogue no longer lists?`)) return;
  const uf2 = await folder("wscards/uf2");
  for (const sha of cards.stale) await remove(uf2, `${sha}.uf2`);
  cardsLog.line(`Removed ${cards.stale.length} file(s) no longer in the catalogue.`);
  await cardsScan();
}

// ---------------------------------------------------------------------------------------

function refreshButtons() {
  const off = busy || !root;
  $("pick").disabled = busy;
  if (has.midi) {
    $("baymud-demo-copy").disabled = off;
    $("midi-bundle-copy").disabled = off || !midi.bundlePicked.size;
    $("midi-more-copy").disabled = off || !midi.morePicked.size;
    $("midi-more-load").disabled = off;
  }
  if (has.samples) {
    $("samples-copy").disabled = off || !samples.queue.some((q) => q.state === "waiting");
    $("sistra-demo-copy").disabled = off;
  }
  if (has.cards) {
    $("cards-load").disabled = off;
    $("cards-copy").disabled = off || !cards.list;
    $("cards-prune").disabled = off;
  }
}

function startMidi() {
  $("baymud-demo-copy").addEventListener("click", () => copyDemo("baymud", "baymud-demo-status"));
  $("midi-bundle-copy").addEventListener("click", midiCopyBundle);
  $("midi-more-load").addEventListener("click", midiLoadMore);
  $("midi-more-copy").addEventListener("click", midiCopyMore);
  $("midi-search").addEventListener("input", () => midiRenderMore());
  midiLoadBundle();
}

function startSamples() {
  $("sistra-demo-copy").addEventListener("click", () => copyDemo("sistra", "sistra-demo-status"));
  $("samples-files").addEventListener("change", (event) => {
    samplesAdd([...event.target.files].map((file) => ({ file, sub: "" })));
    event.target.value = "";
  });
  // A chosen folder: each file's webkitRelativePath starts with the folder's own name.
  $("samples-dir").addEventListener("change", (event) => {
    const items = [...event.target.files].slice(0, kMaxFiles).map((file) => {
      const parts = (file.webkitRelativePath || file.name).split("/");
      parts.pop();
      return { file, sub: parts.filter((p) => !p.startsWith(".")).length === parts.length ? parts.join("/") : null };
    }).filter((item) => item.sub !== null);
    samplesAdd(items);
    event.target.value = "";
  });
  const drop = $("drop");
  drop.addEventListener("dragover", (event) => { event.preventDefault(); drop.classList.add("over"); });
  drop.addEventListener("dragleave", () => drop.classList.remove("over"));
  drop.addEventListener("drop", async (event) => {
    event.preventDefault();
    drop.classList.remove("over");
    // The entries have to be taken now, before the event is over; reading them can wait.
    const entries = [...event.dataTransfer.items]
      .map((item) => (item.kind === "file" && item.webkitGetAsEntry ? item.webkitGetAsEntry() : null))
      .filter(Boolean);
    if (!entries.length) {
      samplesAdd([...event.dataTransfer.files].map((file) => ({ file, sub: "" })));
      return;
    }
    const items = [];
    for (const entry of entries) await walkEntry(entry, "", items);
    samplesAdd(items);
  });
  $("samples-folder").addEventListener("input", samplesNames);
  $("samples-copy").addEventListener("click", samplesCopy);
  $("samples-clear").addEventListener("click", samplesClear);
  for (const radio of document.querySelectorAll('input[name="rate"]')) radio.addEventListener("change", samplesTotal);
}

function startCards() {
  $("cards-load").addEventListener("click", cardsLoad);
  $("cards-copy").addEventListener("click", cardsCopy);
  $("cards-prune").addEventListener("click", () => exclusive(cardsPrune));
  $("cards-search").addEventListener("input", cardsRender);
  $("cards-skip-16mb").addEventListener("change", cardsRender);
  for (const radio of document.querySelectorAll('input[name="cards-show"]')) radio.addEventListener("change", cardsRender);
}

function start() {
  if (!("showDirectoryPicker" in window)) {
    $("unsupported").hidden = false;
    $("pick").disabled = true;
    return;
  }
  $("pick").addEventListener("click", pickCard);
  if (has.midi) startMidi();
  if (has.samples) startSamples();
  if (has.cards) startCards();
  refreshButtons();
}

start();
