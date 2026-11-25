// The simulator's codec, on the browser's audio thread. The firmware's audio task fills
// the speaker ring in the module's shared memory, this plays it, and the microphone goes
// the other way into the mic ring. Each ring is the read count, the write count, then
// 8192 16-bit samples (host/sim/src/web/audio.cpp).
const RING_FRAMES = 8192;
const MASK = RING_FRAMES - 1;

class SimAudio extends AudioWorkletProcessor {
  constructor() {
    super();
    this.ready = false;
    // The context should run at the board's 32kHz. If a browser won't, samples are held
    // or skipped to keep time, which is rough but keeps the pitch.
    this.step = 32000 / sampleRate;
    this.phase = 0;
    this.port.onmessage = (e) => {
      const { memory, speaker, mic } = e.data;
      this.u32 = new Uint32Array(memory);
      this.i16 = new Int16Array(memory);
      this.speaker = speaker;
      this.mic = mic;
      this.ready = true;
    };
  }

  process(inputs, outputs) {
    if (!this.ready) return true;
    const out = outputs[0][0];
    const u32 = this.u32;
    const i16 = this.i16;

    const readAt = this.speaker >> 2;
    const samples = (this.speaker + 8) >> 1;
    let read = Atomics.load(u32, readAt);
    const write = Atomics.load(u32, readAt + 1);
    for (let i = 0; i < out.length; i++) {
      if (read === write) {
        out[i] = 0;  // an underrun: the firmware didn't keep up
        continue;
      }
      out[i] = i16[samples + (read & MASK)] / 32768;
      this.phase += this.step;
      while (this.phase >= 1 && read !== write) {
        read = (read + 1) >>> 0;
        this.phase -= 1;
      }
    }
    Atomics.store(u32, readAt, read);

    const input = inputs[0] && inputs[0][0];
    if (input && this.mic) {
      const micAt = this.mic >> 2;
      const micSamples = (this.mic + 8) >> 1;
      const micRead = Atomics.load(u32, micAt);
      let micWrite = Atomics.load(u32, micAt + 1);
      for (let i = 0; i < input.length; i++) {
        if (((micWrite - micRead) >>> 0) >= RING_FRAMES - 1) break;  // full: drop the rest
        const v = Math.max(-1, Math.min(1, input[i]));
        i16[micSamples + (micWrite & MASK)] = Math.round(v * 32767);
        micWrite = (micWrite + 1) >>> 0;
      }
      Atomics.store(u32, micAt + 1, micWrite);
    }
    return true;
  }
}

registerProcessor("sim-audio", SimAudio);
