// Flashes Bay Mud, Workshop Cardputer or both, the way `pio run -t upload` does
// (firmware/upload_slot.py): the bootloader, partition table and otadata always, then each
// chosen firmware in its own slot. nvs and storage are left alone unless the user asks to
// erase everything. Sistra Cardputer and Clackputer are each their own set, with their own
// partition table, and can't be picked with the others.
import { ESPLoader, Transport } from "https://cdn.jsdelivr.net/npm/esptool-js@0.7.0/bundle.js";

const ESPRESSIF_VID = 0x303a;
const USB_JTAG_SERIAL_PID = 0x1001; // the chip's own USB serial port, as in download mode
// firmware/components/platform/src/usb_midi.cpp: every firmware's but Workshop Cardputer's.
const MIDI_USB_PID = 0x4008;

const NAMES = {
  baymud: "Bay Mud", workshop: "Workshop Cardputer", sistra: "Sistra Cardputer", clackputer: "Clackputer",
};
// Each of these goes on a board alone. What flashing it replaces, to ask first.
const ALONE = {
  sistra: "Bay Mud and Workshop Cardputer, and Bay Mud's presets and projects",
  clackputer: "whatever firmware is on the board, but not Bay Mud's presets and projects",
};

const $ = (id) => document.getElementById(id);
const picks = Object.fromEntries(Object.keys(NAMES).map((k) => [k, $(`pick-${k}`)]));
const flashButton = $("flash");
const statusBox = $("status");
const progress = $("progress");
const logBox = $("log");

let manifest = null;
let busy = false;

function log(text) {
  logBox.textContent += text + "\n";
  logBox.scrollTop = logBox.scrollHeight;
}

function setStatus(text, kind = "") {
  statusBox.hidden = !text;
  statusBox.textContent = text;
  statusBox.className = "notice" + (kind ? " " + kind : "");
}

function chosen() {
  return Object.keys(picks).filter((k) => picks[k].checked);
}

function startsIn() {
  const both = chosen();
  if (both.length === 1) return both[0];
  return document.querySelector('input[name="start"]:checked').value;
}

// Picking one that goes on a board alone clears the others, and the other way.
function exclusive(event) {
  const picked = event.target;
  if (!picked.checked) return;
  const alone = Object.keys(ALONE).some((k) => picks[k] === picked);
  for (const [k, input] of Object.entries(picks)) {
    if (input !== picked && (alone || k in ALONE)) input.checked = false;
  }
}

function update() {
  const list = chosen();
  for (const k of Object.keys(ALONE)) $(`${k}-note`).hidden = !picks[k].checked;
  $("first-time").hidden = list.some((k) => k in ALONE);
  $("start-in").hidden = list.length !== 2;
  $("start-only").textContent = list.length === 1 ? `It will start in ${NAMES[list[0]]}.` : "";
  $("start-only").hidden = list.length !== 1;
  flashButton.disabled = busy || !manifest || !("serial" in navigator) || list.length === 0;
  for (const k of Object.keys(picks)) picks[k].disabled = busy;
}

function kb(bytes) {
  return `${Math.round(bytes / 1024)} KB`;
}

const RELEASES = "https://github.com/philmillman/cardputer-suite/releases/tag/";
const RELEASE_NAMES = {
  "bay-mud": NAMES.baymud,
  "workshop-cardputer": NAMES.workshop,
  "sistra-cardputer": NAMES.sistra,
  "clackputer": NAMES.clackputer,
};

function element(tag, text = "", className = "") {
  const node = document.createElement(tag);
  node.textContent = text;
  if (className) node.className = className;
  return node;
}

// Each firmware's single image (web/build.py's single_files()), saved under its versioned
// name, with its hash, what flashing it at 0x0 does, and its release.
function showDownloads(single) {
  const rows = $("downloads-table").tBodies[0];
  rows.replaceChildren();
  for (const [slug, name] of Object.entries(RELEASE_NAMES)) {
    const file = single[slug];
    if (!file) continue;
    const saveAs = `${slug}-${file.version}.bin`;
    const link = element("a", saveAs);
    link.href = file.path;
    link.download = saveAs;
    const release = element("a", "GitHub release");
    release.href = `${RELEASES}${slug}-v${file.version}`;
    const row = rows.insertRow();
    row.insertCell().append(element("strong", name), ` ${file.version}`);
    row.insertCell().append(link, ` ${kb(file.size).replace(" ", "\u00a0")}`, element("span", `SHA-256 ${file.sha256}`, "sha"));
    row.insertCell().append(`${file.note} `, release);
  }
  const first = Object.keys(RELEASE_NAMES).find((slug) => single[slug]);
  if (first) {
    $("downloads-esptool").textContent =
      `esptool.py --chip esp32s3 write_flash 0x0 ${first}-${single[first].version}.bin`;
  }
}

async function loadManifest() {
  try {
    const response = await fetch("firmware/manifest.json", { cache: "no-cache" });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    manifest = await response.json();
    // Each firmware's version, as its System page will show it and the changelog numbers it.
    const versions = manifest.versions || {};
    for (const key of Object.keys(NAMES)) {
      const version = versions[key] ? `${versions[key]} · ` : "";
      $(`meta-${key}`).textContent = version + kb(manifest.parts[`${key}-firmware`].size);
    }
    showDownloads(manifest.single || {});
    $("build").textContent = `Built ${manifest.built} from ${manifest.commit}` +
      (manifest.dirty ? " with local changes" : "");
  } catch (err) {
    setStatus(`Couldn't load the firmware list (${err.message}).`, "error");
  }
  update();
}

async function fetchPart(key) {
  const part = manifest.parts[key];
  const response = await fetch(part.path, { cache: "no-cache" });
  if (!response.ok) throw new Error(`Couldn't download ${part.path} (HTTP ${response.status})`);
  const data = new Uint8Array(await response.arrayBuffer());
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
  const hex = Array.from(digest, (b) => b.toString(16).padStart(2, "0")).join("");
  if (hex !== part.sha256) throw new Error(`${part.path} didn't download completely. Reload and try again.`);
  return { key, data, address: part.offset, md5: part.md5 };
}

function partsFor(list, start) {
  const alone = list.find((k) => k in ALONE);
  if (alone) {
    return ["bootloader", "partitions", "otadata", "firmware"].map((part) => `${alone}-${part}`);
  }
  const keys = ["common-bootloader", "common-partitions",
    start === "workshop" ? "common-otadata-ota0" : "common-otadata-factory"];
  if (list.includes("baymud")) keys.push("baymud-firmware");
  if (list.includes("workshop")) keys.push("workshop-firmware");
  return keys;
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ESP32-S3's RTC_CNTL_OPTION1_REG and its FORCE_DOWNLOAD_BOOT bit, which Fn+b sets
// (main/app/board_system.cpp). Left set, a reset goes straight back into download mode.
const RTC_CNTL_OPTION1_REG = 0x6000812c;
const RTC_CNTL_FORCE_DOWNLOAD_BOOT = 0x1;

// esptool.py's ESP32-S3 hard reset: clear forced download mode, then RTS pulls EN low,
// with DTR (IO0) left high so it boots normally.
async function hardReset(loader, transport) {
  try {
    await loader.writeReg(RTC_CNTL_OPTION1_REG, 0, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
  } catch (err) {
    log(`Couldn't clear forced download mode: ${err?.message || err}`);
  }
  await transport.setDTR(false);
  await transport.setRTS(true);
  await sleep(200);
  await transport.setRTS(false);
}

async function flash() {
  const list = chosen();
  const start = startsIn();
  const erase = $("erase").checked;
  if (erase && !confirm("Erase everything on the Cardputer, including settings, presets and projects?")) {
    return;
  }
  const alone = list.find((k) => k in ALONE);
  if (!erase && alone && !confirm(`${NAMES[alone]} replaces ${ALONE[alone]}. Flash it?`)) {
    return;
  }

  let port;
  try {
    port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_VID }] });
  } catch (err) {
    // NotFoundError is the user closing the picker without choosing a port.
    if (err?.name !== "NotFoundError") setStatus(`Couldn't ask for a port: ${err?.message || err}`, "error");
    else setStatus("No port chosen. Check the Cardputer is in download mode (step 2), then try again.");
    return;
  }

  const { usbProductId } = port.getInfo();
  if (usbProductId === MIDI_USB_PID) {
    setStatus("That's a firmware running, not download mode. Press Fn+b on the Cardputer, then try again.", "error");
    return;
  }

  busy = true;
  update();
  logBox.textContent = "";
  progress.hidden = false;
  progress.value = 0;
  let transport;
  try {
    setStatus("Downloading the firmware…");
    const parts = await Promise.all(partsFor(list, start).map(fetchPart));
    for (const p of parts) log(`${p.key}: ${p.data.length} bytes at 0x${p.address.toString(16)}`);

    setStatus("Connecting to the Cardputer…");
    transport = new Transport(port, false);
    const loader = new ESPLoader({
      transport,
      // The chip's own USB port runs at full speed whatever the baud rate, so there's no
      // need to change it (and reopen the port) after the stub starts.
      baudrate: 115200,
      romBaudrate: 115200,
      terminal: { clean() {}, writeLine: log, write: (t) => log(t) },
    });
    await loader.main();
    if (loader.chip.CHIP_NAME !== "ESP32-S3") {
      throw new Error(`That's an ${loader.chip.CHIP_NAME}, not a Cardputer-ADV's ESP32-S3.`);
    }

    if (erase) {
      setStatus("Erasing the whole flash… (this takes a while)");
      await loader.eraseFlash();
    }

    const total = parts.reduce((n, p) => n + p.data.length, 0);
    const before = parts.map((_, i) => parts.slice(0, i).reduce((n, p) => n + p.data.length, 0));
    let md5Index = 0;
    setStatus(`Flashing ${list.map((k) => NAMES[k]).join(" and ")}…`);
    await loader.writeFlash({
      fileArray: parts.map((p) => ({ data: p.data, address: p.address })),
      flashSize: "keep",
      flashMode: "keep",
      flashFreq: "keep",
      eraseAll: false,
      compress: true,
      // The board checks each image's MD5 after writing it; build.py worked them out.
      calculateMD5Hash: () => parts[md5Index++].md5,
      reportProgress: (i, written, size) => {
        progress.value = (before[i] + parts[i].data.length * (size ? written / size : 0)) / total;
      },
    });
    progress.value = 1;

    log("Restarting…");
    await hardReset(loader, transport);
    setStatus(`Done. The Cardputer should start in ${NAMES[start]}. If the screen stays dark, ` +
      "unplug it and plug it back in.", "ok");
  } catch (err) {
    console.error(err);
    log(String(err?.stack || err));
    let message = err?.message || String(err);
    if (/Failed to connect|Timed out|timeout/i.test(message)) {
      message = "The Cardputer didn't answer. Check it's in download mode (step 2) and try again.";
    } else if (/Failed to open serial port/i.test(message)) {
      message = "Couldn't open the port. Close anything else using it (a serial monitor, another tab) and try again.";
    }
    setStatus(message, "error");
    $("log-box").open = true;
  } finally {
    try { await transport?.disconnect(); } catch { /* already gone */ }
    busy = false;
    update();
  }
}

for (const input of Object.values(picks)) input.addEventListener("change", exclusive);
for (const input of [...Object.values(picks), ...document.querySelectorAll('input[name="start"]')]) {
  input.addEventListener("change", update);
}
flashButton.addEventListener("click", flash);

// A manual's "Flash" link names its firmware (?firmware=baymud): tick it alone, and start in it.
const wanted = new URLSearchParams(location.search).get("firmware");
if (Object.hasOwn(picks, wanted)) {
  for (const k of Object.keys(picks)) picks[k].checked = k === wanted;
  const start = document.querySelector(`input[name="start"][value="${wanted}"]`);
  if (start) start.checked = true;
}
update();

if (!("serial" in navigator)) $("unsupported").hidden = false;
loadManifest();
