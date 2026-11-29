// Folders and files on a Cardputer's SD card, through the File System Access API (Chrome
// and Edge). Shared by the SD card page and the preset editor, which both remember the
// card under the same picker id, so the folder chosen on one is offered on the other.

export const canPickFolders = () => typeof window !== "undefined" && "showDirectoryPicker" in window;

// Folder names that mean someone picked a folder on the card rather than the card.
const INSIDE = ["midi", "devices", "setups", "samples", "wscards", "uf2", "sistra", "profiles",
  "baymud", "presets", "projects"];

// Asks for the card's top folder, with leave to edit it. Returns {dir, warning}, or
// {error} (null error when the person cancelled).
export async function pickCard() {
  let dir;
  try {
    dir = await window.showDirectoryPicker({ id: "cardputer-sd", mode: "readwrite" });
  } catch (error) {
    return { error: error.name === "AbortError" ? null : `Couldn't open it: ${error.message}` };
  }
  if ((await dir.requestPermission({ mode: "readwrite" })) !== "granted") {
    return { error: "The page needs to be allowed to edit the card." };
  }
  const warning = INSIDE.includes(dir.name.toLowerCase())
    ? " That looks like a folder on the card, not the card itself; choose its top folder." : "";
  return { dir, warning };
}

// The folder at `path` under `root` ("midi/devices"), made if `create`. Null if missing.
export async function folderIn(root, path, create = false) {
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
export async function files(dir) {
  const out = new Map();
  if (!dir) return out;
  for await (const [name, handle] of dir.entries()) {
    if (handle.kind === "file" && !name.startsWith(".")) out.set(name, handle);
  }
  return out;
}

export async function readBytes(dir, name) {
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
export async function writeBytes(dir, name, bytes) {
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

export async function remove(dir, name) {
  try {
    await dir.removeEntry(name);
  } catch (error) {
    if (error.name !== "NotFoundError") throw error;
  }
}
