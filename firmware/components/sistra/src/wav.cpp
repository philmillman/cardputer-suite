#include "sistra/wav.h"

#include <cmath>
#include <cstring>

namespace sistra {
namespace {

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}
void put32(uint8_t* p, uint32_t v) {
  put16(p, static_cast<uint16_t>(v));
  put16(p + 2, static_cast<uint16_t>(v >> 16));
}

constexpr uint32_t kOne = 0xFFFFFFFFu;  // just under 1.0 in 32.32, for the phase test
constexpr uint64_t kUnit = 1ull << 32;

}  // namespace

const char* wavErrorText(WavError error) {
  switch (error) {
    case WavError::None: return "OK";
    case WavError::NotWav: return "not a WAV file";
    case WavError::Unsupported: return "unsupported format";
    case WavError::NoData: return "no sound in it";
  }
  return "?";
}

WavError parseWav(ByteSource& in, WavInfo& out) {
  out = WavInfo{};
  uint8_t head[12];
  if (in.size() < 12 || !in.read(0, head, 12)) return WavError::NotWav;
  if (std::memcmp(head, "RIFF", 4) != 0 || std::memcmp(head + 8, "WAVE", 4) != 0) {
    return WavError::NotWav;
  }
  bool haveFormat = false;
  bool haveData = false;
  uint32_t at = 12;
  // Chunks in any order; stop at the end of the file or once both are found.
  for (int chunks = 0; chunks < 64 && at + 8 <= in.size(); ++chunks) {
    uint8_t chunk[8];
    if (!in.read(at, chunk, 8)) break;
    const uint32_t size = le32(chunk + 4);
    const uint32_t body = at + 8;
    if (std::memcmp(chunk, "fmt ", 4) == 0) {
      uint8_t fmt[40] = {};
      const uint32_t want = size < sizeof(fmt) ? size : sizeof(fmt);
      if (want < 16 || !in.read(body, fmt, want)) return WavError::NotWav;
      uint16_t format = le16(fmt);
      out.channels = le16(fmt + 2);
      out.rate = le32(fmt + 4);
      out.bits = le16(fmt + 14);
      // WAVE_FORMAT_EXTENSIBLE carries the real format in its sub-format GUID.
      if (format == 0xFFFE && want >= 26) format = le16(fmt + 24);
      out.format = format;
      haveFormat = true;
    } else if (std::memcmp(chunk, "data", 4) == 0) {
      out.dataOffset = body;
      const uint32_t left = in.size() - body;
      out.dataBytes = size > left ? left : size;
      haveData = true;
    }
    if (haveFormat && haveData) break;
    // Chunks are padded to an even length.
    const uint64_t next = static_cast<uint64_t>(body) + size + (size & 1u);
    if (next > 0xFFFFFFFFull) break;
    at = static_cast<uint32_t>(next);
  }
  if (!haveFormat) return WavError::NotWav;
  const bool pcm = out.format == 1 &&
                   (out.bits == 8 || out.bits == 16 || out.bits == 24 || out.bits == 32);
  const bool flt = out.format == 3 && out.bits == 32;
  if (!(pcm || flt) || out.channels == 0 || out.channels > 8 || out.rate < 4000 ||
      out.rate > 192000) {
    return WavError::Unsupported;
  }
  if (!haveData) return WavError::NoData;
  out.frames = out.dataBytes / static_cast<uint32_t>(out.bytesPerFrame());
  if (out.frames == 0) return WavError::NoData;
  return WavError::None;
}

void WavConverter::begin(const WavInfo& info, uint32_t targetRate) {
  info_ = info;
  step_ = (static_cast<uint64_t>(info.rate) << 32) / targetRate;
  phase_ = 0;
  prev_ = 0.0f;
  started_ = false;
  made_ = 0;
  // Output frame k sits at source position k * step, so the last one is at or before the
  // last source frame.
  outputFrames_ = info.frames == 0
                      ? 0
                      : static_cast<uint32_t>((static_cast<uint64_t>(info.frames - 1) << 32) /
                                              step_) +
                            1;
  filter_ = info.rate > targetRate;
  if (filter_) {
    // Fourth-order Butterworth at 45% of the new rate, as two biquads.
    const float fc = 0.45f * static_cast<float>(targetRate);
    const float w = 2.0f * 3.14159265f * fc / static_cast<float>(info.rate);
    const float cosw = std::cos(w);
    const float sinw = std::sin(w);
    const float qs[2] = {0.5412f, 1.3066f};
    for (int i = 0; i < 2; ++i) {
      const float alpha = sinw / (2.0f * qs[i]);
      const float a0 = 1.0f + alpha;
      Biquad& b = lowpass_[i];
      b.b0 = (1.0f - cosw) * 0.5f / a0;
      b.b1 = (1.0f - cosw) / a0;
      b.b2 = b.b0;
      b.a1 = -2.0f * cosw / a0;
      b.a2 = (1.0f - alpha) / a0;
      b.z1 = b.z2 = 0.0f;
    }
  }
}

int WavConverter::maxOutput(int inputFrames) const {
  if (step_ == 0) return 0;
  return static_cast<int>((static_cast<uint64_t>(inputFrames) << 32) / step_) + 2;
}

float WavConverter::decode(const uint8_t* frame) const {
  float sum = 0.0f;
  const int bytes = info_.bits / 8;
  for (int c = 0; c < info_.channels; ++c) {
    const uint8_t* p = frame + c * bytes;
    float v = 0.0f;
    if (info_.format == 3) {
      uint32_t raw = le32(p);
      std::memcpy(&v, &raw, sizeof(v));
      if (!(v == v)) v = 0.0f;  // NaN
    } else if (bytes == 1) {
      v = (static_cast<float>(p[0]) - 128.0f) * (1.0f / 128.0f);
    } else if (bytes == 2) {
      v = static_cast<float>(static_cast<int16_t>(le16(p))) * (1.0f / 32768.0f);
    } else if (bytes == 3) {
      const int32_t s = static_cast<int32_t>((static_cast<uint32_t>(p[0]) << 8) |
                                             (static_cast<uint32_t>(p[1]) << 16) |
                                             (static_cast<uint32_t>(p[2]) << 24)) >>
                        8;
      v = static_cast<float>(s) * (1.0f / 8388608.0f);
    } else {
      v = static_cast<float>(static_cast<int32_t>(le32(p))) * (1.0f / 2147483648.0f);
    }
    sum += v;
  }
  return sum / static_cast<float>(info_.channels);
}

int WavConverter::process(const uint8_t* bytes, int frames, int16_t* out, int capacity) {
  const int stride = info_.bytesPerFrame();
  int made = 0;
  auto emit = [&](float v) {
    if (made >= capacity) return;
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    out[made++] = static_cast<int16_t>(std::lrintf(v * 32767.0f));
    ++made_;
  };
  for (int i = 0; i < frames; ++i) {
    float x = decode(bytes + i * stride);
    if (filter_) x = lowpass_[1].run(lowpass_[0].run(x));
    if (!started_) {
      // The first output frame is the first source frame.
      started_ = true;
      prev_ = x;
      emit(x);
      phase_ = step_;
      continue;
    }
    // Every output frame between prev_ and x.
    while (phase_ <= kOne) {
      const float t = static_cast<float>(static_cast<uint32_t>(phase_)) * (1.0f / 4294967296.0f);
      emit(prev_ + (x - prev_) * t);
      phase_ += step_;
    }
    phase_ -= kUnit;
    prev_ = x;
  }
  return made;
}

int WavConverter::finish(int16_t* out) {
  // The last output frame can sit exactly on the last source frame, which only shows once
  // there's no next one.
  if (!started_ || made_ >= outputFrames_) return 0;
  float v = prev_;
  if (v > 1.0f) v = 1.0f;
  if (v < -1.0f) v = -1.0f;
  out[0] = static_cast<int16_t>(std::lrintf(v * 32767.0f));
  ++made_;
  return 1;
}

void writeWavHeader(uint8_t* out, uint32_t rate, uint32_t frames) {
  const uint32_t data = frames * 2u;
  std::memcpy(out, "RIFF", 4);
  put32(out + 4, 36 + data);
  std::memcpy(out + 8, "WAVEfmt ", 8);
  put32(out + 16, 16);
  put16(out + 20, 1);
  put16(out + 22, 1);
  put32(out + 24, rate);
  put32(out + 28, rate * 2u);
  put16(out + 32, 2);
  put16(out + 34, 16);
  std::memcpy(out + 36, "data", 4);
  put32(out + 40, data);
}

}  // namespace sistra
