// The Cardputer simulator's page: loads a firmware built with Emscripten, keeps its flash
// and SD card in IndexedDB, draws its screen, sends it keys and plays its audio.
// host/sim/README.md says how it fits together.
(() => {
  const params = new URLSearchParams(location.search);
  const FIRMWARES = { baymud: "Bay Mud", sistra: "Sistra Cardputer", clack: "Clackputer" };
  const fw = FIRMWARES[params.get("fw")] ? params.get("fw") : "baymud";
  const W = 240;
  const H = 135;

  const canvas = document.getElementById("screen");
  const ctx = canvas.getContext("2d");
  const image = ctx.createImageData(W, H);
  const overlay = document.getElementById("start");
  const status = document.getElementById("status");
  document.title = `${FIRMWARES[fw]}: Cardputer simulator`;
  for (const a of document.querySelectorAll("[data-fw]")) {
    if (a.dataset.fw === fw) a.setAttribute("aria-current", "page");
  }
  // Sistra in its own colours, as its manual and its card on the flasher are.
  document.body.classList.toggle("book-sistra", fw === "sistra");
  document.body.classList.toggle("book-clackputer", fw === "clack");

  if (fw === "clack") {
    document.getElementById("fn-key").innerHTML =
      "<kbd>Ctrl</kbd> is Fn, left <kbd>Option</kbd> is Opt and right <kbd>Option</kbd> is Alt";
    document.getElementById("modes-key").hidden = true;
    document.getElementById("credit").hidden = false;
  }

  // A firmware that restarted itself (a mode change) comes back to the same page.
  const restarted = sessionStorage.getItem("sim-restarted") === fw;
  sessionStorage.removeItem("sim-restarted");
  if (restarted) overlay.textContent = "Restarted. Click or press a key to carry on";

  let runtimeReady = false;
  let gestured = false;
  let started = false;

  const say = (text) => {
    status.textContent = text;
  };

  window.Module = {
    onRuntimeInitialized() {
      runtimeReady = true;
      maybeStart();
    },
    print: (text) => console.log(text),
    printErr: (text) => console.log(text),
  };
  if (!window.crossOriginIsolated) {
    say("This page needs to be served cross-origin isolated (COOP and COEP headers).");
  }
  const script = document.createElement("script");
  script.src = `sim_${fw}.js`;
  document.body.appendChild(script);

  // ---- Starting: a click or key first, since browsers only play sound after one ----

  const begin = () => {
    if (gestured) return;
    gestured = true;
    askForOrientation();
    overlay.textContent = "Starting…";
    maybeStart();
  };
  overlay.addEventListener("click", begin);

  async function maybeStart() {
    if (!runtimeReady || !gestured || started) return;
    started = true;
    try {
      const mic = await startAudio();
      await loadFiles();
      Module._sim_start(restarted ? 1 : 0, mic ? 1 : 0);
      overlay.hidden = true;
      startMidi();
      requestAnimationFrame(draw);
      setInterval(save, 2000);
    } catch (e) {
      console.error(e);
      say(`Couldn't start: ${e.message || e}`);
    }
  }

  // ---- Audio ----

  async function startAudio() {
    let context;
    try {
      context = new AudioContext({ sampleRate: 32000, latencyHint: "interactive" });
    } catch (e) {
      context = new AudioContext({ latencyHint: "interactive" });
    }
    await context.audioWorklet.addModule("audio-worklet.js");
    const node = new AudioWorkletNode(context, "sim-audio", {
      numberOfInputs: 1,
      numberOfOutputs: 1,
      outputChannelCount: [1],
    });
    node.port.postMessage({
      memory: Module.HEAPU8.buffer,
      speaker: Module._sim_speaker_ring(),
      mic: Module._sim_mic_ring(),
    });
    node.connect(context.destination);
    await context.resume();

    // Only Sistra records. ?mic=0 leaves the microphone alone, and ?mic=tone records a
    // 440Hz tone instead, for checking the Record page without one.
    let mic = false;
    if (fw === "sistra" && params.get("mic") === "tone") {
      const tone = new OscillatorNode(context, { frequency: 440 });
      const level = new GainNode(context, { gain: 0.25 });
      tone.connect(level).connect(node);
      tone.start();
      mic = true;
    } else if (fw === "sistra" && params.get("mic") !== "0" && navigator.mediaDevices) {
      try {
        const stream = await navigator.mediaDevices.getUserMedia({
          audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false },
        });
        context.createMediaStreamSource(stream).connect(node);
        mic = true;
      } catch (e) {
        say("No microphone, so the Record page has nothing to record.");
      }
    }
    Module._sim_audio_ready(1, mic ? 1 : 0);
    if (context.sampleRate !== 32000) {
      say(`The browser plays at ${context.sampleRate}Hz rather than the board's 32kHz, so the sound is rougher.`);
    }
    return mic;
  }

  // ---- The flash and the SD card, kept in IndexedDB ----

  const FS = () => Module.FS;
  let saving = false;

  function sync(populate) {
    return new Promise((resolve, reject) =>
      FS().syncfs(populate, (err) => (err ? reject(err) : resolve())),
    );
  }

  function exists(path) {
    try {
      FS().stat(path);
      return true;
    } catch (e) {
      return false;
    }
  }

  function copyTree(from, to) {
    if (!exists(to)) FS().mkdir(to);
    for (const name of FS().readdir(from)) {
      if (name === "." || name === "..") continue;
      const a = `${from}/${name}`;
      const b = `${to}/${name}`;
      if (FS().isDir(FS().stat(a).mode)) {
        copyTree(a, b);
      } else {
        FS().writeFile(b, FS().readFile(a));
      }
    }
  }

  async function loadFiles() {
    FS().mkdir("/sim");
    FS().mount(Module.IDBFS || FS().filesystems.IDBFS, {}, "/sim");
    await sync(true);
    // A new SD card has the demos, device charts and profiles on it, as the desktop's.
    // Clackputer has no use for a card, so its build has nothing to put on one.
    if (exists("/seed") && !exists("/sim/sd/.made")) {
      copyTree("/seed", "/sim/sd");
      FS().writeFile("/sim/sd/.made", "");
      await sync(false);
    }
  }

  async function save() {
    if (saving) return;
    saving = true;
    try {
      await sync(false);
    } catch (e) {
      console.warn("saving to IndexedDB failed", e);
    }
    saving = false;
  }

  document.addEventListener("visibilitychange", () => {
    if (document.hidden && started) save();
  });

  // ---- The screen ----

  let framePtr = 0;
  let shown = -1;

  async function draw() {
    if (Module._sim_restart_requested()) {
      // Saved first, so the restart finds what the firmware wrote on its way out.
      overlay.hidden = false;
      overlay.textContent = "Restarting…";
      while (saving) await new Promise((r) => setTimeout(r, 50));
      await save();
      sessionStorage.setItem("sim-restarted", fw);
      location.reload();
      return;
    }
    if (!framePtr) framePtr = Module._sim_alloc(W * H * 4);
    const frame = Module._sim_frame();
    if (frame !== shown) {
      shown = frame;
      const backlight = Module._sim_copy_frame(framePtr);
      const pixels = Module.HEAPU32.subarray(framePtr >> 2, (framePtr >> 2) + W * H);
      const data = image.data;
      for (let i = 0, j = 0; i < pixels.length; i++, j += 4) {
        const p = pixels[i];
        data[j] = (p >> 16) & 0xff;
        data[j + 1] = (p >> 8) & 0xff;
        data[j + 2] = p & 0xff;
        data[j + 3] = 0xff;
      }
      ctx.putImageData(image, 0, 0);
      canvas.style.filter = backlight < 1000 ? `brightness(${backlight / 1000})` : "";
    }
    requestAnimationFrame(draw);
  }

  // ---- Keys: by where they are on the keyboard, not what they type ----

  const KEY = { fn: 1, shift: 2, opt: 4, alt: 5, tab: 9, enter: 10, del: 8 };
  const CODES = {
    Backquote: "`", Minus: "-", Equal: "=", BracketLeft: "[", BracketRight: "]",
    Backslash: "\\", Semicolon: ";", Quote: "'", Comma: ",", Period: ".", Slash: "/",
    Space: " ", Escape: "`",
    Backspace: KEY.del, Delete: KEY.del, Tab: KEY.tab, Enter: KEY.enter, NumpadEnter: KEY.enter,
    ShiftLeft: KEY.shift, ShiftRight: KEY.shift,
    // Ctrl+number and Ctrl+W belong to the browser outside a Mac, so Option/Alt is Fn too.
    AltLeft: KEY.fn, AltRight: KEY.fn, ControlLeft: KEY.fn, ControlRight: KEY.fn,
  };
  // Clackputer plays rolls with Opt and Alt held, so there only Ctrl is Fn.
  const altIsFn = fw !== "clack";
  if (!altIsFn) Object.assign(CODES, { AltLeft: KEY.opt, AltRight: KEY.alt });
  const ARROWS = { ArrowUp: ";", ArrowDown: ".", ArrowLeft: ",", ArrowRight: "/" };
  const held = new Map();  // code -> [key, arrow], to let go of on blur

  function cardputerKey(code) {
    if (ARROWS[code]) return [ARROWS[code].charCodeAt(0), true];
    let k = CODES[code];
    if (k === undefined && /^Key[A-Z]$/.test(code)) k = code.slice(3).toLowerCase();
    if (k === undefined && /^Digit[0-9]$/.test(code)) k = code.slice(5);
    if (k === undefined) return null;
    return [typeof k === "number" ? k : k.charCodeAt(0), false];
  }

  // Fn and Shift as the firmware last heard them. They follow each event's modifier flags
  // too, since a modifier pressed before the page had focus never sends its own keydown.
  const mods = { [KEY.fn]: false, [KEY.shift]: false };

  function setModifier(key, down) {
    if (mods[key] === down) return;
    mods[key] = down;
    Module._sim_key(key, down ? 1 : 0, 0);
  }

  // When a key comes with no code, as some synthesized ones do, what it types will do.
  const LAYOUT = "`1234567890-=qwertyuiop[]\\asdfghjkl;'zxcvbnm,./ ";
  function fromKey(k) {
    if (k && k.length === 1 && LAYOUT.includes(k.toLowerCase())) return [k.toLowerCase().charCodeAt(0), false];
    return cardputerKey(k);  // Escape, Enter, Tab, the arrows and the like share names
  }

  function onKey(e, pressed) {
    if (!started) {
      if (pressed) begin();
      e.preventDefault();
      return;
    }
    if (e.metaKey) return;  // Cmd is the computer's
    const key = held.get(e.code || e.key) || cardputerKey(e.code) || fromKey(e.key);
    if (!key) return;
    e.preventDefault();
    if (e.repeat) return;  // the board's keys don't repeat
    if (key[0] === KEY.fn || key[0] === KEY.shift) {
      setModifier(key[0], pressed);
      return;
    }
    if (pressed) {
      setModifier(KEY.fn, (altIsFn && e.altKey) || e.ctrlKey);
      setModifier(KEY.shift, e.shiftKey);
      held.set(e.code || e.key, key);
    } else {
      held.delete(e.code || e.key);
    }
    Module._sim_key(key[0], pressed ? 1 : 0, key[1] ? 1 : 0);
  }

  // ---- Motion: a drag on the screen tilts the board, as does tilting a phone ----

  const tilt = { roll: 0, pitch: 0 };
  const clampTilt = (v) => Math.max(-60, Math.min(60, v));
  function sendTilt() {
    if (started) Module._sim_tilt(tilt.roll, tilt.pitch);
  }
  let drag = null;
  canvas.addEventListener("pointerdown", (e) => {
    if (!started) return;
    drag = { x: e.clientX, y: e.clientY };
    canvas.setPointerCapture(e.pointerId);
  });
  canvas.addEventListener("pointermove", (e) => {
    if (!drag) return;
    const r = canvas.getBoundingClientRect();
    tilt.roll = clampTilt(tilt.roll + (120 * (e.clientX - drag.x)) / r.width);
    tilt.pitch = clampTilt(tilt.pitch + (120 * (e.clientY - drag.y)) / r.height);
    drag = { x: e.clientX, y: e.clientY };
    sendTilt();
  });
  const endDrag = () => {
    drag = null;
  };
  canvas.addEventListener("pointerup", endDrag);
  canvas.addEventListener("pointercancel", endDrag);
  document.getElementById("shake").addEventListener("click", () => {
    if (started) Module._sim_shake();
  });
  document.getElementById("level").addEventListener("click", () => {
    tilt.roll = 0;
    tilt.pitch = 0;
    sendTilt();
  });

  // A phone held in portrait: gamma is left and right, beta towards and away from you,
  // taken from how it was held when the page started.
  let orientationZero = null;
  function onOrientation(e) {
    if (e.beta === null || e.gamma === null || !started) return;
    if (!orientationZero) orientationZero = { beta: e.beta, gamma: e.gamma };
    tilt.roll = clampTilt(e.gamma - orientationZero.gamma);
    tilt.pitch = clampTilt(orientationZero.beta - e.beta);
    sendTilt();
  }
  function askForOrientation() {
    const D = window.DeviceOrientationEvent;
    if (!D) return;
    // Safari on iOS asks first, and only from a click or a key.
    if (typeof D.requestPermission === "function") {
      D.requestPermission()
        .then((answer) => {
          if (answer === "granted") window.addEventListener("deviceorientation", onOrientation);
        })
        .catch(() => {});
    } else {
      window.addEventListener("deviceorientation", onOrientation);
    }
  }

  window.addEventListener("keydown", (e) => onKey(e, true));
  window.addEventListener("keyup", (e) => onKey(e, false));
  // A key let go of while the page wasn't looking would stay down for ever.
  window.addEventListener("blur", () => {
    for (const [, key] of held) Module._sim_key(key[0], 0, key[1] ? 1 : 0);
    held.clear();
    setModifier(KEY.fn, false);
    setModifier(KEY.shift, false);
  });

  // ---- USB MIDI, through Web MIDI ----

  // A page can't make a port of its own, so it uses one of the computer's: a synth, a
  // keyboard, or a virtual bus (the IAC Driver on a Mac) to reach a DAW. The picks are kept
  // by port name.
  async function startMidi() {
    if (!navigator.requestMIDIAccess) return;  // Safari
    let access;
    try {
      access = await navigator.requestMIDIAccess({ sysex: false });
    } catch (e) {
      return;  // refused
    }
    const box = document.getElementById("midi");
    const inSelect = document.getElementById("midi-in");
    const outSelect = document.getElementById("midi-out");
    const buffer = Module._sim_alloc(256);
    let input = null;
    let output = null;
    box.hidden = false;

    Module.simMidiSend = (bytes) => {
      if (output) output.send(bytes);
    };

    const fill = (select, ports, saved) => {
      const current = select.value || localStorage.getItem(saved) || "";
      select.length = 1;
      for (const port of ports.values()) select.add(new Option(port.name, port.name));
      select.value = [...ports.values()].some((p) => p.name === current) ? current : "";
    };
    const find = (ports, name) => [...ports.values()].find((p) => p.name === name) || null;

    const pick = () => {
      if (input) input.onmidimessage = null;
      input = find(access.inputs, inSelect.value);
      output = find(access.outputs, outSelect.value);
      localStorage.setItem("sim-midi-in", inSelect.value);
      localStorage.setItem("sim-midi-out", outSelect.value);
      if (input) {
        input.onmidimessage = (e) => {
          const data = e.data;
          if (data.length > 256) return;  // sysex, which the board skips anyway
          Module.HEAPU8.set(data, buffer);
          Module._sim_midi_in(buffer, data.length);
        };
      }
    };

    const refresh = () => {
      fill(inSelect, access.inputs, "sim-midi-in");
      fill(outSelect, access.outputs, "sim-midi-out");
      pick();
    };
    inSelect.addEventListener("change", pick);
    outSelect.addEventListener("change", pick);
    // Plugging a device in or out changes the lists, as plugging into the board would.
    access.onstatechange = refresh;
    refresh();
  }

  // ---- Sistra's samples: WAVs from this computer into /samples/added on the card ----

  const sampleButton = document.getElementById("samples");
  const sampleFiles = document.getElementById("sample-files");
  sampleButton.hidden = fw !== "sistra";
  sampleButton.addEventListener("click", () => sampleFiles.click());
  sampleFiles.addEventListener("change", async () => {
    if (!started) {
      say("Start the simulator first, then add samples.");
      return;
    }
    const folder = "/sim/sd/samples/added";
    if (!exists("/sim/sd/samples")) FS().mkdir("/sim/sd/samples");
    if (!exists(folder)) FS().mkdir(folder);
    const names = [];
    for (const file of sampleFiles.files) {
      // FAT keeps names short and plain, so the card's do too.
      const name = file.name.replace(/[^A-Za-z0-9 ._-]/g, "_").slice(-40);
      FS().writeFile(`${folder}/${name}`, new Uint8Array(await file.arrayBuffer()));
      names.push(name);
    }
    sampleFiles.value = "";
    await save();
    say(`Added ${names.length} to samples/added on the SD card: ${names.join(", ")}`);
  });

  // ---- Starting over ----

  document.getElementById("reset").addEventListener("click", async () => {
    if (!confirm("Erase this browser's board and SD card, and start over as a new board?")) return;
    indexedDB.deleteDatabase("/sim");
    location.reload();
  });
})();
