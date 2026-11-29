// The synth module (synth.wasm, built by `make -C host synth-web`) on the page: it holds the
// preset being edited, reads and writes preset files, and says what every setting is. No
// page and no audio here; the worklet runs its own copy to play.

const encoder = new TextEncoder();
const decoder = new TextDecoder();

// `bytes`: synth.wasm's contents.
export async function loadSynth(bytes) {
  const { instance } = await WebAssembly.instantiate(bytes, {});
  const x = instance.exports;
  x._initialize?.();

  const memory = () => new Uint8Array(x.memory.buffer);
  const readString = (ptr) => {
    const m = memory();
    let end = ptr;
    while (m[end]) end++;
    return decoder.decode(m.subarray(ptr, end));
  };
  const writeString = (ptr, text, max) => {
    const bytes = encoder.encode(text).subarray(0, max);
    memory().set(bytes, ptr);
    memory()[ptr + bytes.length] = 0;
    return bytes.length;
  };

  const info = JSON.parse(readString(x.sw_params_json()));
  const byKey = new Map(info.params.map((p) => [p.key, p]));
  const TEXT_MAX = 8192;  // synth::kPresetTextMax

  return {
    info,
    params: info.params,
    param: (key) => byKey.get(key),

    loadFactory(index) { x.sw_load_factory(index); },
    // False if the text isn't a preset; then nothing changes.
    loadText(text) {
      const n = writeString(x.sw_text(), text, TEXT_MAX);
      return x.sw_load_text(n) === 1;
    },
    saveText() {
      const n = x.sw_save_text();
      return decoder.decode(memory().subarray(x.sw_text(), x.sw_text() + n));
    },
    get name() { return readString(x.sw_name()); },
    set name(text) { writeString(x.sw_name(), text, 63); },

    // `string` 0..5; ignored by effects. set() returns the value as kept, clamped.
    get(string, key) { return x.sw_get(string, byKey.get(key).id); },
    set(string, key, value) { return x.sw_set(string, byKey.get(key).id, value); },
    get perString() { return x.sw_get_per_string() === 1; },
    set perString(on) { x.sw_set_per_string(on ? 1 : 0); },
    // `to` -1: every string.
    copyString(from, to) { x.sw_copy_string(from, to); },

    // The preset as bytes for the worklet (synth/preset_io.h).
    bytes() {
      const ptr = x.sw_preset_bytes();
      return memory().slice(ptr, ptr + info.presetBytes);
    },
  };
}
