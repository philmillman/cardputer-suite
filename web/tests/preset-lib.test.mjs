import { test } from "node:test";
import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";

import {
  presetName, presetFileName, presetFiles, toSlider, fromSlider, formatValue, parseValue,
  groupsFor, effectParams, envelopePoints, keyNote, noteName, isChannelMessage, tidy,
  modGroups, tiltFromPad,
  SLIDER_STEPS, STRINGS,
} from "../src/presets/preset-lib.js";
import { loadSynth } from "../src/presets/synth.js";

// ---- Names

test("preset names keep what the board keeps", () => {
  assert.equal(presetName("  Glass Fog 2!  "), "Glass Fog 2");
  assert.equal(presetName("Ünïcode/slash:bad"), "ncodeslashbad");
  assert.equal(presetName("a".repeat(30)), "a".repeat(16));
  assert.equal(presetName("Sixteen chars ok and more"), "Sixteen chars ok");
  assert.equal(presetName("trailing   "), "trailing");
  assert.equal(presetFileName("Big Pad"), "Big Pad.txt");
  assert.equal(presetFileName("!!!"), "Preset.txt");
});

test("preset files are the .txt ones the board can list", () => {
  assert.deepEqual(presetFiles(["b.txt", "A.TXT", "._a.txt", "notes.md", ".txt", "x".repeat(25) + ".txt"]),
    ["A.TXT", "b.txt"]);
});

// ---- Sliders and values

const param = (over) => ({ key: "k", min: 0, max: 1, unit: "", curve: "linear", ...over });

test("sliders cover each curve's whole range and come back", () => {
  for (const p of [
    param({}),
    param({ curve: "log", min: 20, max: 14400, unit: "Hz" }),
    param({ curve: "squared", min: 0, max: 100, unit: "cents" }),
    param({ curve: "integer", min: 1, max: 3 }),
    param({ min: -4, max: 6, unit: "oct" }),
  ]) {
    assert.equal(fromSlider(p, 0), p.min);
    assert.equal(fromSlider(p, SLIDER_STEPS), p.max);
    for (const t of [0, 137, 500, 999, SLIDER_STEPS]) {
      assert.ok(Math.abs(toSlider(p, fromSlider(p, t)) - t) <= (p.curve === "integer" ? 250 : 2), `${p.curve} at ${t}`);
    }
  }
  const log = param({ curve: "log", min: 20, max: 14400 });
  // Halfway along a log slider is the geometric middle.
  assert.ok(Math.abs(fromSlider(log, 500) - Math.sqrt(20 * 14400)) < 5);
  assert.equal(toSlider(log, 1e9), SLIDER_STEPS);
  assert.equal(toSlider(log, 0), 0);
});

test("values read in their units", () => {
  assert.equal(formatValue(param({ unit: "s", min: 0.0001, max: 10 }), 0.012), "12 ms");
  assert.equal(formatValue(param({ unit: "s", min: 0.0001, max: 10 }), 2.5), "2.5 s");
  assert.equal(formatValue(param({ unit: "Hz", max: 14400 }), 1400), "1.4 kHz");
  assert.equal(formatValue(param({ unit: "Hz", max: 14400 }), 650), "650 Hz");
  assert.equal(formatValue(param({}), 0.42), "42%");
  assert.equal(formatValue(param({ unit: "oct", min: -4, max: 6 }), 1.5), "+1.5 oct");
  assert.equal(formatValue(param({ key: "fm.ratio", max: 16 }), 3.5), "×3.5");
  assert.equal(formatValue(param({ curve: "integer", max: 3 }), 2), "2");
  assert.equal(tidy(1234.5678), 1230);
  assert.equal(tidy(0.012345), 0.0123);
});

test("typed values are read in the units they're shown in", () => {
  const time = param({ unit: "s", max: 10 });
  assert.equal(parseValue(time, "12 ms"), 0.012);
  assert.equal(parseValue(time, "0.5"), 0.5);
  assert.equal(parseValue(param({ unit: "Hz", max: 14400 }), "1.4k"), 1400);
  assert.equal(parseValue(param({ unit: "Hz", max: 14400 }), "1.4 kHz"), 1400);
  assert.equal(parseValue(param({}), "35%"), 0.35);
  assert.equal(parseValue(param({}), "35"), 0.35);
  assert.equal(parseValue(param({}), "0.35"), 0.35);
  assert.equal(parseValue(param({ key: "fm.ratio", max: 16 }), "×2"), 2);
  assert.equal(parseValue(time, "soon"), null);
});

test("an envelope's drawing starts and ends on the floor and peaks at the top", () => {
  const points = envelopePoints({ attack: 0.01, decay: 0.5, sustain: 0.6, release: 2 }, 300, 40);
  assert.deepEqual(points[0], [0, 40]);
  assert.equal(points[1][1], 0);
  assert.equal(points[2][1], 16);
  assert.deepEqual(points.at(-1), [300, 40]);
  for (let i = 1; i < points.length; i++) assert.ok(points[i][0] >= points[i - 1][0]);
});

// ---- Playing

test("the computer's keys are a piano from C of the octave", () => {
  assert.equal(keyNote("a", 3), 48);
  assert.equal(keyNote("w", 3), 49);
  assert.equal(keyNote(";", 3), 64);
  assert.equal(keyNote("q", 3), null);
  assert.equal(noteName(60), "C4");
  assert.equal(noteName(42), "F#2");
  assert.equal(STRINGS[0].note, 64);
  assert.equal(STRINGS[5].note, 40);
});

test("only channel messages go to the synth", () => {
  assert.ok(isChannelMessage([0x91, 60, 100]));
  assert.ok(isChannelMessage([0xc0, 5]));
  assert.ok(!isChannelMessage([0xf8]));
  assert.ok(!isChannelMessage([0xf0, 1, 2, 3, 0xf7]));
  assert.ok(!isChannelMessage([]));
});

test("the tilt pad reads as the board's tilt", () => {
  assert.deepEqual(tiltFromPad(80, 80, 160, 160), { x: 0, y: 0 });
  assert.deepEqual(tiltFromPad(160, 0, 160, 160), { x: 1, y: 1 });     // right edge, top edge down
  assert.deepEqual(tiltFromPad(-20, 200, 160, 160), { x: -1, y: -1 });  // past the pad, clamped
  assert.deepEqual(tiltFromPad(120, 80, 160, 160), { x: 0.5, y: 0 });
});

// ---- The synth itself, when it's been built (make -C host synth-web)

const wasm = fileURLToPath(new URL("../../host/out/synth-web/synth.wasm", import.meta.url));
const built = existsSync(wasm);

test("the synth describes every setting, grouped per engine", { skip: !built && "no synth.wasm" }, async () => {
  const synth = await loadSynth(readFileSync(wasm));
  assert.equal(synth.info.voices, 6);
  assert.equal(synth.info.factory.length, 16);
  assert.equal(synth.info.factory[0], "Tidal Strings");
  const fm = groupsFor(synth.params, 1).map((g) => g.name);
  assert.ok(fm.includes("FM"));
  assert.ok(!fm.includes("Filter"));
  const pad = groupsFor(synth.params, 0).map((g) => g.name);
  assert.deepEqual(pad, ["Output", "Amp envelope", "Filter", "Filter envelope", "Pad", "Vibrato"]);
  assert.deepEqual(effectParams(synth.params).map((p) => p.key),
    ["ensemble", "delay.mix", "delay.time", "delay.feedback", "reverb.mix", "reverb.decay",
      "drive", "grit"]);
  for (const p of synth.params) {
    if (p.curve === "log") assert.ok(p.min > 0, p.key);
    // Every choice names each of its values.
    if (p.curve === "choice") assert.equal(p.choices.length, p.max + 1, p.key);
  }
  const mod = modGroups(synth.params);
  assert.deepEqual(mod.map((g) => g.name), ["LFO 1", "LFO 2", "Routing"]);
  assert.equal(mod[2].params.length, 12);
  const source = synth.param("mod1.source");
  assert.equal(formatValue(source, 3), "Tilt X");
  assert.equal(formatValue(synth.param("engine"), 1), "FM");
  assert.equal(formatValue(synth.param("mod1.amount"), -0.5), "-50%");
});

test("modulation goes through the preset file and the worklet's bytes", { skip: !built && "no synth.wasm" }, async () => {
  const synth = await loadSynth(readFileSync(wasm));
  synth.loadFactory(0);
  assert.ok(!synth.saveText().includes("mod1."));  // nothing routed, nothing written
  synth.set(0, "mod1.source", 4);  // Tilt Y
  synth.set(0, "mod1.target", 0);  // Pitch
  synth.set(0, "mod1.amount", 0.25);
  // The same on every string: modulation is shared, like the effects.
  assert.equal(synth.get(5, "mod1.source"), 4);
  const text = synth.saveText();
  assert.ok(text.includes("mod1.source = tilt_y"));
  assert.ok(text.includes("mod1.target = pitch"));
  synth.loadFactory(1);
  assert.ok(synth.loadText(text));
  assert.equal(synth.get(0, "mod1.amount"), 0.25);
  assert.equal(synth.bytes().length, synth.info.presetBytes);
});

test("presets go through the synth's own file format", { skip: !built && "no synth.wasm" }, async () => {
  const synth = await loadSynth(readFileSync(wasm));
  synth.loadFactory(13);
  assert.equal(synth.name, "Six Synths");
  assert.ok(synth.perString);
  assert.equal(synth.get(0, "engine"), 1);   // FM on the high string
  assert.equal(synth.get(5, "engine"), 2);   // Mono on the low one
  assert.equal(synth.set(2, "cutoff", 1e9), 14400);  // clamped
  synth.name = "Tower Two";
  const text = synth.saveText();
  assert.match(text, /^name = Tower Two$/m);
  assert.match(text, /^\[string 3\]$/m);

  synth.loadFactory(0);
  assert.ok(synth.loadText(text));
  assert.equal(synth.name, "Tower Two");
  assert.equal(synth.get(2, "cutoff"), 14400);
  assert.ok(!synth.loadText("not a preset at all"));
  assert.equal(synth.name, "Tower Two");  // a refused file changes nothing

  synth.perString = false;
  assert.doesNotMatch(synth.saveText(), /\[string/);
  synth.perString = true;  // every string starts from the first
  assert.equal(synth.get(5, "engine"), synth.get(0, "engine"));
  synth.set(0, "fm.ratio", 7);
  synth.copyString(0, 4);
  assert.equal(synth.get(4, "fm.ratio"), 7);
  assert.equal(synth.bytes().length, synth.info.presetBytes);
});
