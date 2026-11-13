// The command layouts follow the Workshop Computer site's flasher (picoboot.js and
// commands.js, MIT, Piers Finlayson) and the pico-sdk's picoboot.h.
#include "cards/picoboot.h"

#include <cstring>

namespace cards {
namespace picoboot {

namespace {

void put32(uint8_t* out, uint32_t value) {
  out[0] = static_cast<uint8_t>(value);
  out[1] = static_cast<uint8_t>(value >> 8);
  out[2] = static_cast<uint8_t>(value >> 16);
  out[3] = static_cast<uint8_t>(value >> 24);
}

uint32_t get32(const uint8_t* in) {
  return static_cast<uint32_t>(in[0]) | (static_cast<uint32_t>(in[1]) << 8) |
         (static_cast<uint32_t>(in[2]) << 16) | (static_cast<uint32_t>(in[3]) << 24);
}

// The part every command shares. Args are left zero for the caller.
void header(uint8_t* out, uint32_t token, uint8_t command, uint8_t argBytes, uint32_t dataBytes) {
  std::memset(out, 0, kCommandBytes);
  put32(out, kMagic);
  put32(out + 4, token);
  out[8] = command;
  out[9] = argBytes;
  put32(out + 12, dataBytes);
}

}  // namespace

const char* statusText(uint32_t code) {
  switch (code) {
    case kOk: return "ok";
    case kUnknownCommand: return "unknown command";
    case kInvalidCommandLength: return "bad command length";
    case kInvalidTransferLength: return "bad transfer length";
    case kInvalidAddress: return "bad address";
    case kBadAlignment: return "bad alignment";
    case kInterleavedWrite: return "interleaved write";
    case kRebooting: return "restarting";
    default: return "no answer";
  }
}

void encodeExitXip(uint32_t token, uint8_t* out) { header(out, token, kExitXip, 0, 0); }

void encodeFlashErase(uint32_t token, uint32_t address, uint32_t size, uint8_t* out) {
  header(out, token, kFlashErase, 8, 0);
  put32(out + 16, address);
  put32(out + 20, size);
}

void encodeWrite(uint32_t token, uint32_t address, uint32_t size, uint8_t* out) {
  header(out, token, kWrite, 8, size);
  put32(out + 16, address);
  put32(out + 20, size);
}

void encodeRead(uint32_t token, uint32_t address, uint32_t size, uint8_t* out) {
  header(out, token, kRead, 8, size);
  put32(out + 16, address);
  put32(out + 20, size);
}

void encodeReboot(uint32_t token, uint32_t pc, uint32_t sp, uint32_t delayMs, uint8_t* out) {
  header(out, token, kReboot, 12, 0);
  put32(out + 16, pc);
  put32(out + 20, sp);
  put32(out + 24, delayMs);
}

void decodeStatus(const uint8_t* in, Status& out) {
  out.token = get32(in);
  out.code = get32(in + 4);
  out.command = in[8];
  out.inProgress = in[9] != 0;
}

void Session::noteFailure() {
  uint8_t raw[kStatusBytes] = {};
  lastStatus_ = kUnknownError;
  lastBusy_ = false;
  if (transport_.control(kRequestTypeIn, kRequestGetStatus, raw, kStatusBytes, kCommandTimeoutMs)) {
    Status status;
    decodeStatus(raw, status);
    // A failure the ROM calls "ok" is one it never saw, so it stays unknown.
    if (status.code != kOk) lastStatus_ = status.code;
    lastBusy_ = status.inProgress;
  }
}

bool Session::command(const uint8_t* bytes, const uint8_t* dataOut, uint8_t* dataIn, uint32_t size,
                      uint32_t ackTimeoutMs) {
  ++token_;
  const bool reads = (bytes[8] & 0x80) != 0;
  bool ok = transport_.bulkOut(bytes, kCommandBytes, kCommandTimeoutMs);
  if (ok && size) {
    if (reads) {
      ok = transport_.bulkIn(dataIn, static_cast<int>(size), kDataTimeoutMs) ==
           static_cast<int>(size);
    } else {
      ok = transport_.bulkOut(dataOut, static_cast<int>(size), kDataTimeoutMs);
    }
  }
  if (ok) {
    if (reads) {
      const uint8_t zero = 0;
      ok = transport_.bulkOut(&zero, 1, ackTimeoutMs);
    } else {
      uint8_t packet[kPacketBytes];
      ok = transport_.bulkIn(packet, kPacketBytes, ackTimeoutMs) >= 0;
    }
  }
  if (ok) {
    lastStatus_ = kOk;
    lastBusy_ = false;
  } else {
    noteFailure();
  }
  return ok;
}

bool Session::reset() {
  const bool ok =
      transport_.control(kRequestTypeOut, kRequestInterfaceReset, nullptr, 0, kCommandTimeoutMs);
  lastStatus_ = ok ? kOk : kUnknownError;
  lastBusy_ = false;
  return ok;
}

bool Session::exitXip() {
  uint8_t bytes[kCommandBytes];
  encodeExitXip(token_, bytes);
  return command(bytes, nullptr, nullptr, 0, kCommandTimeoutMs);
}

bool Session::erase(uint32_t address, uint32_t size, uint32_t timeoutMs) {
  uint8_t bytes[kCommandBytes];
  encodeFlashErase(token_, address, size, bytes);
  return command(bytes, nullptr, nullptr, 0, timeoutMs);
}

bool Session::write(uint32_t address, const uint8_t* data, uint32_t size) {
  uint8_t bytes[kCommandBytes];
  encodeWrite(token_, address, size, bytes);
  return command(bytes, data, nullptr, size, kWriteTimeoutMs);
}

bool Session::read(uint32_t address, uint8_t* out, uint32_t size) {
  uint8_t bytes[kCommandBytes];
  encodeRead(token_, address, size, bytes);
  return command(bytes, nullptr, out, size, kCommandTimeoutMs);
}

bool Session::reboot(uint32_t delayMs) {
  uint8_t bytes[kCommandBytes];
  encodeReboot(token_, 0, kRebootStack, delayMs, bytes);
  ++token_;
  if (!transport_.bulkOut(bytes, kCommandBytes, kRebootTimeoutMs)) return false;
  uint8_t packet[kPacketBytes];
  transport_.bulkIn(packet, kPacketBytes, kRebootTimeoutMs);
  return true;
}

}  // namespace picoboot
}  // namespace cards
