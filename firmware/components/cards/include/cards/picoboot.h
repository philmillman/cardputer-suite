#pragma once
#include <cstdint>

namespace cards {

// The way to the Computer: one vendor interface with a bulk endpoint each way and a
// control pipe. The board does this over USB; tests do it over a pretend Computer.
class Transport {
 public:
  virtual ~Transport() = default;
  // A control request to the interface, with wValue 0. `data` is sent, or filled for an
  // IN request type, and may be null when `length` is 0.
  virtual bool control(uint8_t requestType, uint8_t request, uint8_t* data, int length,
                       uint32_t timeoutMs) = 0;
  virtual bool bulkOut(const uint8_t* data, int length, uint32_t timeoutMs) = 0;
  // One IN transfer of up to `capacity` bytes, which must be a multiple of 64. Returns
  // how many arrived, which is fewer when the Computer sent a short or empty packet, or
  // -1 on an error or timeout.
  virtual int bulkIn(uint8_t* out, int capacity, uint32_t timeoutMs) = 0;
};

// PICOBOOT, the RP2040 boot ROM's own protocol for reading and writing its flash, as the
// Workshop Computer site's flasher and picotool speak it.
//
// A command is 32 bytes on bulk OUT, little-endian:
//   0   u32  kMagic
//   4   u32  token, counting up from 1
//   8   u8   command id; bit 7 set means its data comes back to us
//   9   u8   how many bytes of args are used
//   10  u16  0
//   12  u32  data bytes to follow
//   16       args, 16 bytes
// Then the data, if any, in the command's direction. Then an acknowledgement the other
// way: after a command that sent data or had none, the Computer answers with an empty IN
// packet; after a Read, we send one zero byte.
namespace picoboot {

constexpr uint16_t kVendorId = 0x2E8A;
constexpr uint16_t kProductIdRp2040 = 0x0003;
constexpr uint8_t kInterfaceClass = 0xFF;

constexpr uint32_t kMagic = 0x431FD10B;
constexpr int kCommandBytes = 32;
constexpr int kStatusBytes = 16;
constexpr int kPacketBytes = 64;

enum Command : uint8_t {
  kExclusiveAccess = 0x01,
  kReboot = 0x02,
  kFlashErase = 0x03,
  kWrite = 0x05,
  kExitXip = 0x06,
  kRead = 0x84,
};

// Control requests, to the interface.
constexpr uint8_t kRequestTypeOut = 0x41;
constexpr uint8_t kRequestTypeIn = 0xC1;
constexpr uint8_t kRequestInterfaceReset = 0x41;
constexpr uint8_t kRequestGetStatus = 0x42;

// What the ROM says went wrong with the last command.
enum StatusCode : uint32_t {
  kOk = 0,
  kUnknownCommand = 1,
  kInvalidCommandLength = 2,
  kInvalidTransferLength = 3,
  kInvalidAddress = 4,
  kBadAlignment = 5,
  kInterleavedWrite = 6,
  kRebooting = 7,
  kUnknownError = 8,
};
const char* statusText(uint32_t code);

struct Status {
  uint32_t token = 0;
  uint32_t code = 0;
  uint8_t command = 0;
  bool inProgress = false;
};

// Each fills `out` (kCommandBytes).
void encodeExitXip(uint32_t token, uint8_t* out);
// `address` and `size` are multiples of 4096.
void encodeFlashErase(uint32_t token, uint32_t address, uint32_t size, uint8_t* out);
// `address` is a multiple of 256. `size` bytes follow.
void encodeWrite(uint32_t token, uint32_t address, uint32_t size, uint8_t* out);
// `size` bytes come back.
void encodeRead(uint32_t token, uint32_t address, uint32_t size, uint8_t* out);
// Restarts the chip after `delayMs`. With pc 0 it starts the card the usual way.
void encodeReboot(uint32_t token, uint32_t pc, uint32_t sp, uint32_t delayMs, uint8_t* out);
// Reads the answer to kRequestGetStatus (kStatusBytes).
void decodeStatus(const uint8_t* in, Status& out);

// Where the boot ROM puts the stack when it restarts into the card.
constexpr uint32_t kRebootStack = 0x20042000;

// How long each step may take. The ROM erases 4KB at a time, about 45ms each and 400ms at
// worst, so 64KB is under a second on a healthy card and a few seconds on a slow one.
// These are for telling a stuck Computer from a slow one.
constexpr uint32_t kCommandTimeoutMs = 2000;
constexpr uint32_t kDataTimeoutMs = 2000;
constexpr uint32_t kEraseTimeoutMs = 15000;
// For the first erase, of one 4KB sector. With nothing in the slot the ROM can wait for
// the missing card for ever, and this is how soon that's called.
constexpr uint32_t kFirstEraseTimeoutMs = 3000;
constexpr uint32_t kWriteTimeoutMs = 10000;
constexpr uint32_t kRebootTimeoutMs = 1000;

// One conversation with a Computer in its boot ROM. Every call is a whole command; a
// false means the conversation is over and the cable should be replugged, because a
// stalled endpoint can't be trusted afterwards.
class Session {
 public:
  explicit Session(Transport& transport) : transport_(transport) {}

  // Clears whatever a previous conversation left half done, including an erase that's
  // waiting on a card that isn't there.
  bool reset();
  // Takes the flash out of its run-in-place mode, so it can be erased and written. Once
  // is enough: the ROM doesn't go back by itself.
  bool exitXip();
  // `address` and `size` are multiples of 4096.
  bool erase(uint32_t address, uint32_t size, uint32_t timeoutMs = kEraseTimeoutMs);
  // `address` is a multiple of 256; `size` is a multiple of 256, up to 4096.
  bool write(uint32_t address, const uint8_t* data, uint32_t size);
  // `size` is a multiple of 64, up to 4096.
  bool read(uint32_t address, uint8_t* out, uint32_t size);
  // Restarts the Computer into its card. True when the command went out; the Computer
  // may drop off the bus before it answers, so the answer isn't waited on.
  bool reboot(uint32_t delayMs = 500);

  // After a false: what the ROM said about the last command, or kUnknownError when it
  // couldn't be asked or had nothing to say.
  uint32_t lastStatus() const { return lastStatus_; }
  // After a false: the ROM could be asked, and said the command was still running.
  bool lastBusy() const { return lastBusy_; }

 private:
  bool command(const uint8_t* bytes, const uint8_t* dataOut, uint8_t* dataIn, uint32_t size,
               uint32_t ackTimeoutMs);
  void noteFailure();

  Transport& transport_;
  uint32_t token_ = 1;
  uint32_t lastStatus_ = kOk;
  bool lastBusy_ = false;
};

}  // namespace picoboot
}  // namespace cards
