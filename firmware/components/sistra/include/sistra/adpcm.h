#pragma once
#include <cstdint>

// IMA ADPCM, the pool's smaller way of keeping a sample: 4 bits a frame instead of 16, so
// about four times the sound fits, with some hiss on quiet or bright sounds.
//
// A sample is a run of 256-frame blocks of 132 bytes each, so playback can start in any
// block. A block is its first frame as is (int16), the step index it starts from (u8) and
// a spare byte, then the other 255 frames as nibbles, low nibble first. A short last block
// is padded; nothing reads past a sample's last frame.
namespace sistra::adpcm {

constexpr int kBlockFrames = 256;
constexpr int kHeaderBytes = 4;
constexpr int kBlockBytes = kHeaderBytes + kBlockFrames / 2;

constexpr uint32_t blocksFor(uint32_t frames) {
  return (frames + kBlockFrames - 1) / kBlockFrames;
}
constexpr uint32_t bytesFor(uint32_t frames) { return blocksFor(frames) * kBlockBytes; }

// How far from the last block's step index each block's start is searched, so a block
// starting on a jump in level doesn't lag behind it. 88 searches them all.
constexpr int kSearch = 8;

// Codes `n` frames (1..256) into one block at `out`. `index` is the step index the last
// block ended on, 0 for the first, and is left where this block ends.
void encodeBlock(const int16_t* in, int n, int& index, uint8_t* out, int search = kSearch);

// All 256 frames of a block, the padding of a short last block too.
void decodeBlock(const uint8_t* block, int16_t* out);

// Where a decoder is in a block: the last frame it decoded and the step index after it.
struct Decoder {
  int predictor;
  int index;
};
// A decoder at a block's first frame, which is `firstFrame(block)`.
Decoder startBlock(const uint8_t* block);
// Frames `from` to `to` - 1 of a block (1 <= from <= to <= 256) into out[from..to-1], from
// a decoder at frame from - 1, which is left at frame to - 1.
void decodeRange(const uint8_t* block, int from, int to, Decoder& d, int16_t* out);

// The block's first frame, read from its header without decoding.
inline int16_t firstFrame(const uint8_t* block) {
  return static_cast<int16_t>(static_cast<uint16_t>(block[0] | block[1] << 8));
}

}  // namespace sistra::adpcm
