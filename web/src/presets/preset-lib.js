// The preset editor's rules, with no page and no audio, so Node can test them. What each
// setting is, its range and which engines use it come from the synth itself
// (sw_params_json in host/synth-web/synth_web.cpp); this is how the page shows them.

// Presets on the SD card, where the board's Sound page imports them from
// (ui::kSdPresetsFolder).
export const PRESETS_FOLDER = "baymud/presets";
export const PRESET_EXTENSION = ".txt";
export const NAME_MAX = 16;  // ui::kPresetNameLength

// The strings, 0 being the high one, as the board numbers them.
export const STRINGS = [
  { label: "1", name: "high E", note: 64 },
  { label: "2", name: "B", note: 59 },
  { label: "3", name: "G", note: 55 },
  { label: "4", name: "D", note: 50 },
  { label: "5", name: "A", note: 45 },
  { label: "6", name: "low E", note: 40 },
];

export const ENGINES = [
  { key: "pad", label: "Pad", what: "Up to three detuned saws through a filter" },
  { key: "fm", label: "FM", what: "Two operators: electric pianos, bells and keys" },
  { key: "mono", label: "Mono", what: "A saw and a sub square through a filter, with glide" },
];

// The groups in the order the page shows them. Envelopes get a drawing.
export const GROUP_ORDER = ["Output", "Amp envelope", "Filter", "Filter envelope", "Pad", "Mono",
  "FM", "Vibrato"];
// The modulation's groups, shared by every string.
export const MOD_GROUP_ORDER = ["LFO 1", "LFO 2", "Routing"];
export const ENVELOPES = {
  "Amp envelope": ["amp.attack", "amp.decay", "amp.sustain", "amp.release"],
  "Filter envelope": ["fenv.attack", "fenv.decay", "fenv.sustain", "fenv.release"],
};

// A name the board takes as it is: letters, numbers, spaces, - and _, at most 16, as
// ui::cleanProjectName keeps them. It's also the file's name on the card.
export function presetName(text) {
  let out = "";
  for (const c of String(text)) {
    if (out.length === NAME_MAX) break;
    if (!/[A-Za-z0-9 _-]/.test(c)) continue;
    if (c === " " && out.length === 0) continue;
    out += c;
  }
  return out.replace(/ +$/, "");
}

export const presetFileName = (name) => (presetName(name) || "Preset") + PRESET_EXTENSION;

// The preset files in a folder's listing, by name, as the board lists them: .txt, with a
// name it can show (24 characters at most, ui::kSdPresetNameLength).
export function presetFiles(names) {
  return [...names]
    .filter((n) => n.toLowerCase().endsWith(PRESET_EXTENSION) && !n.startsWith(".") &&
      n.length - PRESET_EXTENSION.length <= 24 && n.length > PRESET_EXTENSION.length)
    .sort((a, b) => a.localeCompare(b, undefined, { sensitivity: "base" }));
}

// ---- Sliders. Every slider runs 0..SLIDER_STEPS; the curve says how values lie along it.

export const SLIDER_STEPS = 1000;

export function toSlider(param, value) {
  const { min, max, curve } = param;
  let t;
  if (curve === "log") t = Math.log(value / min) / Math.log(max / min);
  else if (curve === "squared") t = Math.sqrt(Math.max(0, (value - min) / (max - min)));
  else t = (value - min) / (max - min);
  if (!Number.isFinite(t)) t = 0;
  return Math.round(Math.min(1, Math.max(0, t)) * SLIDER_STEPS);
}

export function fromSlider(param, position) {
  const { min, max, curve } = param;
  const t = Math.min(1, Math.max(0, position / SLIDER_STEPS));
  let v;
  if (curve === "log") v = min * Math.pow(max / min, t);
  else if (curve === "squared") v = min + (max - min) * t * t;
  else v = min + (max - min) * t;
  if (curve === "integer" || curve === "choice") v = Math.round(v);
  return tidy(v);
}

// Three significant figures, which is finer than an ear can tell any of these apart.
export function tidy(v) {
  if (v === 0 || !Number.isFinite(v)) return 0;
  return Number(v.toPrecision(3));
}

// How a value reads: "12 ms", "1.4 kHz", "35%", "+1.5 oct".
export function formatValue(param, v) {
  const { unit, max, curve, key } = param;
  if (curve === "integer") return String(Math.round(v));
  if (curve === "choice") {
    const choices = param.choices ?? ENGINES;
    return choices[Math.round(v)]?.label ?? String(v);
  }
  switch (unit) {
    case "s":
      return v < 1 ? `${tidy(v * 1000)} ms` : `${tidy(v)} s`;
    case "Hz":
      return v >= 1000 ? `${tidy(v / 1000)} kHz` : `${tidy(v)} Hz`;
    case "cents":
      return `${tidy(v)} cents`;
    case "oct":
      return `${v > 0 ? "+" : ""}${tidy(v)} oct`;
    case "oct/oct":
      return `${Math.round(v * 100)}%`;
    case "":
      if (key === "fm.ratio") return `×${tidy(v)}`;
      if (max <= 1) return `${Math.round(v * 100)}%`;
      return String(tidy(v));
    default:
      return `${tidy(v)} ${unit}`;
  }
}

// Reads a typed value in the units it's shown in ("12 ms", "1.4k", "35%"), or null.
export function parseValue(param, text) {
  const s = String(text).trim().toLowerCase().replace(/^×|^x/, "");
  const m = s.match(/^([+-]?\d*\.?\d+)\s*(ms|s|khz|k|hz|%|cents?|oct)?$/);
  if (!m) return null;
  let v = Number(m[1]);
  const suffix = m[2] || "";
  if (suffix === "ms") v /= 1000;
  else if (suffix === "khz" || suffix === "k") v *= 1000;
  else if (suffix === "%") v /= 100;
  else if (!suffix && param.unit === "" && param.max <= 1 && v > 1) v /= 100;  // "35" means 35%
  return Number.isFinite(v) ? v : null;
}

// The Patch settings an engine uses, in groups, in GROUP_ORDER.
export function groupsFor(params, engineIndex) {
  const bit = 1 << engineIndex;
  const groups = new Map(GROUP_ORDER.map((g) => [g, []]));
  for (const p of params) {
    if (p.scope !== "patch" || p.curve === "choice" || !(p.engines & bit)) continue;
    if (!groups.has(p.group)) groups.set(p.group, []);
    groups.get(p.group).push(p);
  }
  return [...groups].filter(([, list]) => list.length).map(([name, list]) => ({ name, params: list }));
}

export const effectParams = (params) => params.filter((p) => p.scope === "fx");

// The modulation settings in their groups: two LFOs, then the four routes.
export function modGroups(params) {
  const groups = new Map(MOD_GROUP_ORDER.map((g) => [g, []]));
  for (const p of params) {
    if (p.scope !== "mod") continue;
    if (!groups.has(p.group)) groups.set(p.group, []);
    groups.get(p.group).push(p);
  }
  return [...groups].filter(([, list]) => list.length).map(([name, list]) => ({ name, params: list }));
}

// Tilt from a point in a pad `w` by `h`: the point is the edge of the board that's tipped
// down. Right is +X and top is +Y, as the board reads them; the middle is level.
export function tiltFromPad(x, y, w, h) {
  const unit = (v, size) => Math.min(1, Math.max(-1, size > 0 ? (2 * v) / size - 1 : 0));
  return { x: tidy(unit(x, w)), y: tidy(-unit(y, h)) };
}

// An ADSR as points to draw, in a box `w` by `h`: attack, decay and release take room in
// proportion to the cube root of their times, so a 5ms attack and a 3s release both show.
export function envelopePoints({ attack, decay, sustain, release }, w, h) {
  const len = (s) => Math.cbrt(Math.max(s, 0.0001));
  const hold = 0.35;
  const total = len(attack) + len(decay) + len(release) + hold;
  const x = (u) => (u / total) * w;
  const y = (level) => h - level * h;
  const a = len(attack);
  const d = a + len(decay);
  const r = d + hold;
  return [[0, h], [x(a), y(1)], [x(d), y(sustain)], [x(r), y(sustain)], [w, h]]
    .map(([px, py]) => [Number(px.toFixed(1)), Number(py.toFixed(1))]);
}

// ---- Playing it from the computer's keyboard, as the board's Keys page does: the home
// row and the one above it are a piano, z and x move the octave.

export const PIANO_KEYS = "awsedftgyhujkolp;";
export function keyNote(key, octave) {
  const i = PIANO_KEYS.indexOf(key);
  return i < 0 ? null : 12 * (octave + 1) + i;
}

// A note's name: "C4" for 60.
export function noteName(note) {
  const names = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
  return `${names[note % 12]}${Math.floor(note / 12) - 1}`;
}

// Whether a MIDI message is one the synth plays from (notes, CCs, bends, pressure): any
// channel message of 3 bytes or fewer.
export function isChannelMessage(data) {
  return data.length >= 1 && data.length <= 3 && data[0] >= 0x80 && data[0] < 0xf0;
}
