// The preset editor: the page, the sound and the SD card. The rules are in preset-lib.js;
// the synth itself (synth.wasm) holds the preset, so what's on screen is always what it
// would play and save.

import {
  PRESETS_FOLDER, STRINGS, ENGINES, ENVELOPES, presetName, presetFileName, presetFiles,
  toSlider, fromSlider, formatValue, parseValue, groupsFor, effectParams, envelopePoints,
  modGroups, tiltFromPad,
  PIANO_KEYS, keyNote, noteName, isChannelMessage, SLIDER_STEPS,
} from "./preset-lib.js";
import { loadSynth } from "./synth.js";
import { canPickFolders, pickCard, folderIn, files, readBytes, writeBytes } from "../sd/sd-fs.js";

const $ = (id) => document.getElementById(id);
const STORE = "baymud-preset-editor";

let synth = null;
let wasmBytes = null;
let string = 0;       // the string being edited, when each has its own sound
let baseline = "";    // the preset as last opened or saved, for Undo and the changed marks
let baselineValues = null;
let root = null;      // the SD card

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

// ---------------------------------------------------------------------------------------
// The preset

// Every value, so the page can mark what's changed since the preset was opened.
function snapshot() {
  const values = {};
  for (const p of synth.params) {
    if (p.scope !== "patch") values[p.key] = synth.get(0, p.key);
    else for (let s = 0; s < STRINGS.length; s++) values[`${s}:${p.key}`] = synth.get(s, p.key);
  }
  return values;
}

// After opening a preset: it's the one Undo goes back to.
function opened(message = "") {
  string = 0;
  baseline = synth.saveText();
  baselineValues = snapshot();
  renderAll();
  push(true);
  status("preset-status", message, message ? "ok" : "");
}

const edited = () => synth.saveText() !== baseline;

let saveTimer = 0;
function remember() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => {
    try {
      localStorage.setItem(STORE, JSON.stringify({ text: synth.saveText(), baseline }));
    } catch {
      // Private windows can refuse; the editor works without it.
    }
  }, 300);
  $("revert").disabled = !edited();
}

// The sound changed: tell the worklet. `fresh` for a different preset, so held notes
// stop as they do when the board changes preset; otherwise they take the edit.
function push(fresh = false) {
  audio.node?.port.postMessage({ type: "preset", bytes: synth.bytes(), fresh });
  remember();
}

// ---------------------------------------------------------------------------------------
// Drawing the editor

function renderAll() {
  $("name").value = synth.name;
  document.querySelector(`input[name="layout"][value="${synth.perString ? "each" : "one"}"]`).checked = true;
  renderStrings();
  renderPatch();
  renderEffects();
  renderModulation();
  $("revert").disabled = !edited();
}

function renderStrings() {
  const each = synth.perString;
  if (!each) string = 0;
  $("string-tabs").hidden = !each;
  $("copy-row").hidden = !each;
  const tabs = $("string-tabs");
  tabs.replaceChildren(...STRINGS.map((s, i) => {
    const engine = ENGINES[synth.get(i, "engine")].label;
    const tab = el("button", { type: "button", class: "tab", role: "tab" },
      `String ${s.label}`, el("span", { class: "what" }, `${s.name} · ${engine}`));
    tab.setAttribute("aria-selected", String(i === string));
    tab.addEventListener("click", () => { string = i; renderStrings(); renderPatch(); });
    return tab;
  }));
  $("copy-to").replaceChildren(el("option", { value: "" }, "a string…"),
    ...STRINGS.map((s, i) => i === string ? null : el("option", { value: String(i) }, `String ${s.label}, ${s.name}`)));
  $("patch-title").textContent = each ? `String ${STRINGS[string].label}: ${STRINGS[string].name}` : "The sound";
}

function renderPatch() {
  const engine = synth.get(string, "engine");
  $("engines").replaceChildren(...ENGINES.map((e, i) => {
    const button = el("button", { type: "button", class: "engine", role: "radio" },
      e.label, el("span", { class: "what" }, e.what));
    button.setAttribute("aria-checked", String(i === engine));
    button.addEventListener("click", () => {
      if (synth.get(string, "engine") === i) return;
      synth.set(string, "engine", i);
      // The engine takes over at the next note, as on the board.
      push();
      renderStrings();
      renderPatch();
    });
    return button;
  }));
  $("groups").replaceChildren(...groupsFor(synth.params, engine).map((g) => group(g.name, g.params, string)));
}

function renderEffects() {
  $("effects").replaceChildren(group("Effects", effectParams(synth.params), 0));
}

function renderModulation() {
  $("modulation").replaceChildren(...modGroups(synth.params).map((g) => group(g.name, g.params, 0)));
}

function group(name, params, s) {
  const box = el("div", { class: "group" }, el("h3", {}, name));
  const envelope = ENVELOPES[name];
  let redraw = () => {};
  if (envelope) {
    const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    svg.setAttribute("viewBox", "0 0 300 48");
    svg.setAttribute("preserveAspectRatio", "none");
    svg.setAttribute("aria-hidden", "true");
    const floor = document.createElementNS(svg.namespaceURI, "line");
    floor.setAttribute("class", "floor");
    Object.entries({ x1: 0, y1: 47, x2: 300, y2: 47 }).forEach(([k, v]) => floor.setAttribute(k, v));
    const line = document.createElementNS(svg.namespaceURI, "polyline");
    svg.append(floor, line);
    box.append(svg);
    redraw = () => {
      const [attack, decay, sustain, release] = envelope.map((k) => synth.get(s, k));
      const points = envelopePoints({ attack, decay, sustain, release }, 300, 44)
        .map(([x, y]) => `${x},${y + 2}`).join(" ");
      line.setAttribute("points", points);
    };
    redraw();
  }
  for (const p of params) box.append(control(p, s, redraw));
  return box;
}

// A setting with named values: its name and a menu of them.
function choiceControl(p, s) {
  const id = `p-${p.key.replace(/\W/g, "-")}`;
  const select = el("select", { id },
    ...p.choices.map((c, i) => el("option", { value: String(i) }, c.label)));
  const row = el("div", { class: "param menu" }, el("label", { htmlFor: id }, p.label), select);
  const baseKey = p.scope === "patch" ? `${s}:${p.key}` : p.key;
  const show = () => {
    const v = synth.get(s, p.key);
    select.value = String(Math.round(v));
    row.classList.toggle("changed", baselineValues && baselineValues[baseKey] !== v);
  };
  select.addEventListener("change", () => {
    synth.set(s, p.key, Number(select.value));
    show();
    push();
  });
  row.querySelector("label").addEventListener("dblclick", () => {
    if (!baselineValues) return;
    synth.set(s, p.key, baselineValues[baseKey]);
    show();
    push();
  });
  show();
  return row;
}

// A setting: its name, a slider, and its value, which can be typed.
function control(p, s, redraw) {
  if (p.curve === "choice" && p.choices) return choiceControl(p, s);
  const id = `p-${p.key.replace(/\W/g, "-")}`;
  const slider = el("input", { type: "range", id, min: 0, max: SLIDER_STEPS, step: 1 });
  const text = el("input", { type: "text", spellcheck: false, "aria-label": `${p.label} value` });
  if (p.unit) text.title = `In ${p.unit}; or type with units, like 12 ms or 1.5k`;
  const row = el("div", { class: "param" }, el("label", { htmlFor: id }, p.label), slider, text);

  const baseKey = p.scope === "patch" ? `${s}:${p.key}` : p.key;
  const show = () => {
    const v = synth.get(s, p.key);
    slider.value = toSlider(p, v);
    text.value = formatValue(p, v);
    row.classList.toggle("changed", baselineValues && Math.abs(baselineValues[baseKey] - v) > 1e-6);
  };
  const set = (v) => {
    synth.set(s, p.key, v);
    show();
    redraw();
    push();
  };
  slider.addEventListener("input", () => set(fromSlider(p, Number(slider.value))));
  text.addEventListener("change", () => {
    const v = parseValue(p, text.value);
    if (v === null) show();
    else set(v);
  });
  text.addEventListener("keydown", (e) => {
    if (e.key === "Enter") text.blur();
    if (e.key === "Escape") { show(); text.blur(); }
  });
  // Double-click the name for the value the preset was opened with.
  row.querySelector("label").addEventListener("dblclick", () => {
    if (baselineValues) set(baselineValues[baseKey]);
  });
  show();
  return row;
}

// ---------------------------------------------------------------------------------------
// The preset's controls

function wirePreset() {
  $("factory").replaceChildren(el("option", { value: "" }, "Choose a factory preset…"),
    ...synth.info.factory.map((name, i) => el("option", { value: String(i) }, `F${String(i + 1).padStart(2, "0")} ${name}`)));
  $("factory").addEventListener("change", () => {
    const value = $("factory").value;
    if (value === "") return;
    if (edited() && !confirm("Start again from this factory preset? Your changes are lost.")) {
      $("factory").value = "";
      return;
    }
    synth.loadFactory(Number(value));
    opened();
    $("factory").value = "";
  });

  $("name").addEventListener("input", () => {
    synth.name = presetName($("name").value);
    remember();
  });
  $("name").addEventListener("change", () => {
    const clean = presetName($("name").value);
    $("name").value = clean;
    synth.name = clean;
    remember();
  });

  for (const radio of document.querySelectorAll('input[name="layout"]')) {
    radio.addEventListener("change", () => {
      synth.perString = radio.value === "each" && radio.checked;
      push();
      renderStrings();
      renderPatch();
    });
  }
  $("copy-all").addEventListener("click", () => {
    synth.copyString(string, -1);
    push();
    renderStrings();
    status("preset-status", `String ${STRINGS[string].label}'s sound is on every string.`, "ok");
  });
  $("copy-to").addEventListener("change", () => {
    const to = $("copy-to").value;
    if (to === "") return;
    synth.copyString(string, Number(to));
    push();
    status("preset-status", `Copied string ${STRINGS[string].label} to string ${STRINGS[Number(to)].label}.`, "ok");
    renderStrings();
  });

  $("revert").addEventListener("click", () => {
    synth.loadText(baseline);
    opened("Back as it was opened.");
  });

  $("download").addEventListener("click", () => {
    const text = synth.saveText();
    const a = el("a", { href: URL.createObjectURL(new Blob([text], { type: "text/plain" })), download: presetFileName(synth.name) });
    document.body.append(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  });

  $("open-file").addEventListener("change", async () => {
    const file = $("open-file").files[0];
    $("open-file").value = "";
    if (file) openText(await file.text(), file.name);
  });
}

function openText(text, fileName) {
  if (edited() && !confirm(`Open ${fileName}? Your changes are lost.`)) return;
  if (!synth.loadText(text)) {
    status("preset-status", `${fileName} isn't a Bay Mud preset.`, "error");
    return;
  }
  // A file without a name line is named after itself, as the board names it.
  if (!synth.name) synth.name = presetName(fileName.replace(/\.txt$/i, ""));
  opened(`Opened ${fileName}.`);
}

// ---------------------------------------------------------------------------------------
// The SD card

async function scanCard() {
  const list = $("card-presets");
  const dir = await folderIn(root, PRESETS_FOLDER);
  const names = presetFiles((await files(dir)).keys());
  list.hidden = false;
  if (!names.length) {
    list.replaceChildren(el("p", { class: "dim" }, "No presets on the card yet."));
    return;
  }
  list.replaceChildren(...names.map((name) => {
    const open = el("button", { type: "button", class: "quiet small" }, "Open");
    open.addEventListener("click", async () => {
      const bytes = await readBytes(dir, name);
      if (bytes) openText(new TextDecoder().decode(bytes), name);
    });
    return el("div", { class: "pick" }, el("span", { class: "pick-name" }, name.replace(/\.txt$/i, "")),
      el("span", { class: "pick-meta" }), open);
  }));
}

function wireCard() {
  if (!canPickFolders()) {
    $("no-folders").hidden = false;
    $("pick").disabled = true;
    return;
  }
  $("pick").addEventListener("click", async () => {
    const { dir, warning, error } = await pickCard();
    if (!dir) {
      if (error) status("card-status", error, "error");
      return;
    }
    root = dir;
    document.body.classList.add("has-card");
    $("save-card").disabled = false;
    status("card-status", `Saving to "${dir.name}".` + warning, warning ? "error" : "ok");
    await scanCard();
  });
  $("save-card").addEventListener("click", async () => {
    const name = presetName(synth.name);
    if (!name) {
      status("card-status", "Give the preset a name first.", "error");
      $("name").focus();
      return;
    }
    synth.name = name;
    $("name").value = name;
    const fileName = presetFileName(name);
    try {
      const dir = await folderIn(root, PRESETS_FOLDER, true);
      if ((await files(dir)).has(fileName) && !confirm(`Replace ${fileName} on the card?`)) return;
      const text = synth.saveText();
      await writeBytes(dir, fileName, new TextEncoder().encode(text));
      baseline = text;
      baselineValues = snapshot();
      renderAll();
      status("card-status", `Saved /${PRESETS_FOLDER}/${fileName}. On the board: Sound page, Import from SD card.`, "ok");
      await scanCard();
    } catch (error) {
      status("card-status", `Couldn't save it: ${error.message}`, "error");
    }
  });
}

// ---------------------------------------------------------------------------------------
// Playing it

const audio = {
  ctx: null, node: null, starting: null, octave: 3, held: new Map(), midiInput: null,
  tilt: { x: 0, y: 0 },
};

async function startAudio() {
  if (audio.ctx) {
    if (audio.ctx.state !== "running") await audio.ctx.resume();
    return;
  }
  if (audio.starting) return audio.starting;
  // Safari on a phone only gives its tilt to a page that asks from a click.
  window.DeviceOrientationEvent?.requestPermission?.().catch(() => {});
  audio.starting = (async () => {
    // The board's rate, so the synth does exactly what it does there.
    const ctx = new AudioContext({ sampleRate: 32000, latencyHint: "interactive" });
    await ctx.audioWorklet.addModule(new URL("synth-worklet.js", import.meta.url));
    const node = new AudioWorkletNode(ctx, "baymud-synth", {
      numberOfInputs: 0,
      outputChannelCount: [2],
      processorOptions: { wasm: wasmBytes },
    });
    node.connect(ctx.destination);
    audio.ctx = ctx;
    audio.node = node;
    push(true);
    node.port.postMessage({ type: "tilt", ...audio.tilt });
    $("audio").textContent = "Sound on";
    $("audio").classList.add("on");
  })();
  try {
    await audio.starting;
  } catch (error) {
    status("load-error", `The sound couldn't start: ${error.message}`, "error");
  } finally {
    audio.starting = null;
  }
}

async function note(s, n, on, velocity = 100) {
  if (on) await startAudio();
  audio.node?.port.postMessage({ type: "note", string: s, note: n, velocity, on });
}

const keyString = () => Number($("key-string").value);

// The tilt pad stands in for the board's motion: the dot is the edge that's tipped down.
// On a phone, tilting the phone does it, from how it was held when the sound started.
function wireMotion() {
  const pad = $("tilt-pad");
  const dot = $("tilt-dot");
  const readout = $("tilt-value");
  const send = (x, y) => {
    audio.tilt = { x, y };
    dot.style.left = `${(x + 1) * 50}%`;
    dot.style.top = `${(1 - y) * 50}%`;
    readout.textContent = `X ${x >= 0 ? "+" : ""}${x.toFixed(2)}  Y ${y >= 0 ? "+" : ""}${y.toFixed(2)}`;
    audio.node?.port.postMessage({ type: "tilt", x, y });
  };
  const fromPointer = (e) => {
    const r = pad.getBoundingClientRect();
    const t = tiltFromPad(e.clientX - r.left, e.clientY - r.top, r.width, r.height);
    send(t.x, t.y);
  };
  pad.addEventListener("pointerdown", (e) => {
    pad.setPointerCapture(e.pointerId);
    fromPointer(e);
  });
  pad.addEventListener("pointermove", (e) => {
    if (pad.hasPointerCapture(e.pointerId)) fromPointer(e);
  });
  pad.addEventListener("keydown", (e) => {
    const step = { ArrowLeft: [-0.1, 0], ArrowRight: [0.1, 0], ArrowUp: [0, 0.1], ArrowDown: [0, -0.1] }[e.key];
    if (!step) return;
    e.preventDefault();
    const { x, y } = audio.tilt;
    const clamp = (v) => Math.round(Math.max(-1, Math.min(1, v)) * 10) / 10;
    send(clamp(x + step[0]), clamp(y + step[1]));
  });
  $("tilt-level").addEventListener("click", () => send(0, 0));
  $("shake").addEventListener("click", () => audio.node?.port.postMessage({ type: "shake" }));
  let zero = null;
  window.addEventListener("deviceorientation", (e) => {
    if (e.beta === null || e.gamma === null || !audio.node) return;
    if (!zero) zero = { beta: e.beta, gamma: e.gamma };
    const unit = (deg) => Math.max(-1, Math.min(1, deg / 40));  // the board's 40 degrees
    send(unit(e.gamma - zero.gamma), unit(zero.beta - e.beta));
  });
  send(0, 0);
}

function wireAudio() {
  $("key-string").replaceChildren(...STRINGS.map((s, i) =>
    el("option", { value: String(i) }, `string ${s.label} (${s.name})`)));
  $("audio").addEventListener("click", async () => {
    if (audio.ctx?.state === "running") {
      await audio.ctx.suspend();
      $("audio").textContent = "Sound off";
      $("audio").classList.remove("on");
    } else {
      await startAudio();
      $("audio").textContent = "Sound on";
      $("audio").classList.add("on");
    }
  });
  $("panic").addEventListener("click", () => audio.node?.port.postMessage({ type: "panic" }));
  $("strum").addEventListener("click", async () => {
    await startAudio();
    // Low string first, as a downstroke.
    [...STRINGS.keys()].reverse().forEach((s, i) => {
      setTimeout(() => note(s, STRINGS[s].note, true, 96), i * 35);
      setTimeout(() => note(s, STRINGS[s].note, false), 1800 + i * 35);
    });
  });
  $("octave-down").addEventListener("click", () => setOctave(audio.octave - 1));
  $("octave-up").addEventListener("click", () => setOctave(audio.octave + 1));
  setOctave(audio.octave);

  // The computer's keyboard, when it isn't typing into something.
  const typing = (e) => e.target.closest("input[type=text], select, textarea") || e.metaKey || e.ctrlKey || e.altKey;
  // A menu keeps the keyboard after it's used, and keys typed into a menu pick from it, so
  // after choosing a preset with the mouse the keys played nothing. A menu picked with the
  // mouse lets go once it's changed; one worked from the keyboard keeps it.
  document.addEventListener("pointerdown", (e) => {
    if (e.target instanceof HTMLSelectElement) e.target.dataset.byPointer = "1";
  });
  document.addEventListener("change", (e) => {
    const menu = e.target;
    if (!(menu instanceof HTMLSelectElement) || !menu.dataset.byPointer) return;
    delete menu.dataset.byPointer;
    menu.blur();
  });
  document.addEventListener("keydown", (e) => {
    if (e.target instanceof HTMLSelectElement) delete e.target.dataset.byPointer;
  }, true);
  window.addEventListener("keydown", (e) => {
    if (e.repeat || typing(e)) return;
    if (e.key === "z") return setOctave(audio.octave - 1);
    if (e.key === "x") return setOctave(audio.octave + 1);
    const n = keyNote(e.key, audio.octave);
    if (n === null || audio.held.has(e.key)) return;
    e.preventDefault();
    const s = keyString();
    audio.held.set(e.key, { s, n });
    keyDown(n, true);
    note(s, n, true);
  });
  window.addEventListener("keyup", (e) => {
    const held = audio.held.get(e.key);
    if (!held) return;
    audio.held.delete(e.key);
    keyDown(held.n, false);
    note(held.s, held.n, false);
  });
  window.addEventListener("blur", () => {
    for (const { s, n } of audio.held.values()) { note(s, n, false); keyDown(n, false); }
    audio.held.clear();
  });

  // MIDI in: asked for the first time the list is opened.
  let asked = false;
  $("midi-in").addEventListener("pointerdown", async () => {
    if (asked || !navigator.requestMIDIAccess) return;
    asked = true;
    try {
      const access = await navigator.requestMIDIAccess({ sysex: false });
      const fill = () => {
        const current = $("midi-in").value;
        $("midi-in").replaceChildren(el("option", { value: "" }, "Off"),
          ...[...access.inputs.values()].map((i) => el("option", { value: i.id }, i.name)));
        $("midi-in").value = current;
      };
      fill();
      access.onstatechange = fill;
      $("midi-in").addEventListener("change", () => {
        if (audio.midiInput) audio.midiInput.onmidimessage = null;
        audio.midiInput = access.inputs.get($("midi-in").value) || null;
        if (!audio.midiInput) return;
        startAudio();
        audio.midiInput.onmidimessage = (m) => {
          if (isChannelMessage(m.data)) audio.node?.port.postMessage({ type: "midi", data: [...m.data] });
        };
      });
    } catch (error) {
      status("load-error", `MIDI isn't available: ${error.message}`, "error");
    }
  });
  if (!navigator.requestMIDIAccess) $("midi-in").disabled = true;
}

function setOctave(octave) {
  audio.octave = Math.min(7, Math.max(0, octave));
  $("octave").textContent = `C${audio.octave}`;
  drawKeyboard();
}

// Two octaves from C of the octave, labelled with the computer keys that play them.
function drawKeyboard() {
  const board = $("keyboard");
  const first = 12 * (audio.octave + 1);
  const notes = Array.from({ length: 25 }, (_, i) => first + i);
  const isBlack = (n) => [1, 3, 6, 8, 10].includes(n % 12);
  const whites = notes.filter((n) => !isBlack(n));
  const width = 100 / whites.length;
  let w = 0;
  board.replaceChildren(...notes.map((n) => {
    const black = isBlack(n);
    const left = black ? (w - 0.3) * width : (w++) * width;
    const key = el("div", { class: "key" + (black ? " black" : "") });
    key.dataset.note = String(n);
    key.style.left = `${left}%`;
    key.style.width = `${black ? width * 0.6 : width}%`;
    key.title = noteName(n);
    const pc = PIANO_KEYS[n - first];
    if (pc) key.append(el("span", { class: "label" }, pc));
    let down = false;
    key.addEventListener("pointerdown", (e) => {
      e.preventDefault();
      key.setPointerCapture(e.pointerId);
      down = true;
      key.classList.add("down");
      key.dataset.string = String(keyString());
      note(keyString(), n, true);
    });
    const up = () => {
      if (!down) return;
      down = false;
      key.classList.remove("down");
      note(Number(key.dataset.string), n, false);
    };
    key.addEventListener("pointerup", up);
    key.addEventListener("pointercancel", up);
    return key;
  }));
}

function keyDown(n, down) {
  $("keyboard").querySelector(`[data-note="${n}"]`)?.classList.toggle("down", down);
}

// ---------------------------------------------------------------------------------------
// Start

async function main() {
  try {
    const response = await fetch(new URL("synth.wasm", import.meta.url));
    if (!response.ok) throw new Error(`synth.wasm: ${response.status} ${response.statusText}`);
    wasmBytes = await response.arrayBuffer();
    synth = await loadSynth(wasmBytes.slice(0));
  } catch (error) {
    status("load-error", `The synth didn't load, so the editor can't run: ${error.message}`, "error");
    return;
  }
  wirePreset();
  wireCard();
  wireAudio();
  wireMotion();

  // Back where it was left, if this browser remembers.
  let saved = null;
  try { saved = JSON.parse(localStorage.getItem(STORE) || "null"); } catch { saved = null; }
  if (saved?.baseline && synth.loadText(saved.baseline)) {
    baseline = synth.saveText();
    baselineValues = snapshot();
    if (saved.text) synth.loadText(saved.text);
    renderAll();
  } else {
    synth.loadFactory(0);
    opened();
  }
}

main();
