// Plays the preset being edited: the board's synth (synth.wasm) inside an AudioWorklet.
// The page sends the wasm's bytes when it makes the node, then messages:
//   {type: "preset", bytes, fresh}  the preset (synth/preset_io.h); fresh for a new sound
//   {type: "note", string, note, velocity, on}
//   {type: "midi", data}           a channel message, through the board's guitar input
//   {type: "tilt", x, y}           the board's tilt, -1..1 each way
//   {type: "shake"}
//   {type: "panic"}

class BayMudSynth extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const module = new WebAssembly.Module(options.processorOptions.wasm);
    this.x = new WebAssembly.Instance(module, {}).exports;
    this.x._initialize?.();
    this.x.sw_audio_init(sampleRate);
    this.port.onmessage = (event) => this.onMessage(event.data);
  }

  onMessage(m) {
    const x = this.x;
    switch (m.type) {
      case "preset":
        new Uint8Array(x.memory.buffer).set(m.bytes, x.sw_audio_buffer());
        x.sw_audio_preset(m.bytes.length, m.fresh ? 1 : 0);
        break;
      case "note":
        x.sw_audio_note(m.string, m.note, m.velocity, m.on ? 1 : 0);
        break;
      case "midi":
        x.sw_audio_midi(m.data[0], m.data[1] ?? 0, m.data[2] ?? 0);
        break;
      case "tilt":
        x.sw_audio_tilt(m.x, m.y);
        break;
      case "shake":
        x.sw_audio_shake();
        break;
      case "panic":
        x.sw_audio_panic();
        break;
    }
  }

  process(inputs, outputs) {
    const out = outputs[0];
    const frames = out[0].length;  // 128, two of the synth's blocks
    const ptr = this.x.sw_audio_render(frames);
    const samples = new Float32Array(this.x.memory.buffer, ptr, frames);
    for (const channel of out) channel.set(samples);
    return true;
  }
}

registerProcessor("baymud-synth", BayMudSynth);
