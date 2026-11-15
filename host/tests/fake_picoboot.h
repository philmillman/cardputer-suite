#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "cards/picoboot.h"

namespace faketest {

// A pretend Computer in its RP2040 boot ROM, for desktop tests. It is the device side of
// PICOBOOT and is deliberately strict: anything the real ROM would stall on, it stalls on,
// so a host-side mistake shows up here and not on a card that was just erased.
class FakeComputer : public cards::Transport {
 public:
  explicit FakeComputer(uint32_t cardBytes = 2 * 1024 * 1024) : flash(cardBytes, 0x00) {}

  // The card's contents. Starts all zero, which stands in for "old firmware".
  std::vector<uint8_t> flash;
  uint32_t cardBytes() const { return static_cast<uint32_t>(flash.size()); }

  // What a read gives with no card in the slot.
  uint8_t emptySlotByte = 0xFF;
  // With this on, an erase or write is refused until an ExitXip has come. The real ROM
  // doesn't refuse, it just writes nothing useful, so this is the fake being stricter to
  // prove the host always sends it. Once is enough: the ROM never goes back by itself,
  // not on a read and not on an interface reset (pico-bootrom-rp2040, async_task.c).
  bool strictXip = true;
  // With no card and this on, an erase never finishes: the ROM waits on the card's busy
  // flag, which an empty slot can hold high for ever (program_flash_generic.c,
  // flash_wait_ready). Its answer never comes, Get Status says the command is still
  // running, and only an interface reset gets the ROM back.
  bool eraseHangs = false;

  // Faults to inject. Each is off at -1 / 0.
  int unplugAfterCalls = -1;  // after this many calls succeed, every call fails
  int refuseCommand = -1;     // the Nth command (0-based) is refused and the pipe stalls
  uint32_t refuseCode = cards::picoboot::kUnknownError;
  uint32_t flipBitAt = 0;  // a write covering this address stores one bit wrong there
  bool rebootAnswers = false;  // whether the ack to Reboot arrives before the device drops off

  // What happened.
  struct Op {
    uint8_t command;
    uint32_t token;
    uint32_t address;
    uint32_t size;
  };
  std::vector<Op> log;  // every accepted command, in order
  int resets = 0;
  bool rebooted = false;
  uint32_t rebootDelayMs = 0;
  int calls = 0;

  bool stalled() const { return stalled_; }
  int count(uint8_t command) const {
    return static_cast<int>(std::count_if(
        log.begin(), log.end(), [command](const Op& op) { return op.command == command; }));
  }

  bool control(uint8_t requestType, uint8_t request, uint8_t* data, int length,
               uint32_t /*timeoutMs*/) override {
    if (!present()) return false;
    namespace pb = cards::picoboot;
    if (requestType == pb::kRequestTypeOut && request == pb::kRequestInterfaceReset &&
        length == 0) {
      // A reset forgets any half-done command, including an erase that's stuck waiting.
      stalled_ = false;
      busy_ = false;
      phase_ = Phase::Idle;
      ++resets;
      return true;
    }
    if (requestType == pb::kRequestTypeIn && request == pb::kRequestGetStatus &&
        length == pb::kStatusBytes && data) {
      std::memset(data, 0, pb::kStatusBytes);
      put32(data, statusToken_);
      put32(data + 4, statusCode_);
      data[8] = statusCommand_;
      data[9] = busy_ ? 1 : 0;  // Only a hung erase is ever still running.
      return true;
    }
    return false;
  }

  bool bulkOut(const uint8_t* data, int length, uint32_t /*timeoutMs*/) override {
    if (!present() || stalled_ || busy_) return false;
    if (length < 0) return protocolError(cards::picoboot::kUnknownError);
    switch (phase_) {
      case Phase::Idle:
        if (length != cards::picoboot::kCommandBytes) {
          return protocolError(cards::picoboot::kInvalidCommandLength);
        }
        return startCommand(data);
      case Phase::DataOut:
        if (static_cast<uint32_t>(length) > remaining_) {
          return protocolError(cards::picoboot::kInvalidTransferLength);
        }
        pending_.insert(pending_.end(), data, data + length);
        remaining_ -= static_cast<uint32_t>(length);
        if (remaining_ == 0) {
          applyWrite();
          phase_ = Phase::Ack;
        }
        return true;
      case Phase::Ack:
        // Only a Read is acknowledged from our side, with exactly one byte.
        if (command_ == cards::picoboot::kRead && length == 1) {
          finishCommand();
          return true;
        }
        return protocolError(cards::picoboot::kUnknownError);
      case Phase::DataIn:
        break;
    }
    return protocolError(cards::picoboot::kUnknownError);
  }

  int bulkIn(uint8_t* out, int capacity, uint32_t /*timeoutMs*/) override {
    if (!present() || stalled_ || busy_) return -1;
    switch (phase_) {
      case Phase::DataIn: {
        if (capacity <= 0 || capacity % cards::picoboot::kPacketBytes != 0) {
          protocolError(cards::picoboot::kUnknownError);
          return -1;
        }
        const uint32_t n = std::min(static_cast<uint32_t>(capacity), remaining_);
        for (uint32_t i = 0; i < n; ++i) out[i] = readByte(address_ + offset_ + i);
        offset_ += n;
        remaining_ -= n;
        if (remaining_ == 0) phase_ = Phase::Ack;
        return static_cast<int>(n);
      }
      case Phase::Ack:
        // The empty packet that acknowledges every command that isn't a Read.
        if (command_ == cards::picoboot::kRead) break;
        if (command_ == cards::picoboot::kFlashErase && flash.empty() && eraseHangs) {
          busy_ = true;
          statusCode_ = cards::picoboot::kOk;
          return -1;
        }
        finishCommand();
        // A rebooting device that answers does so once, then it is gone.
        if (command_ == cards::picoboot::kReboot) gone_ = true;
        return 0;
      case Phase::Idle:
      case Phase::DataOut:
        break;
    }
    protocolError(cards::picoboot::kUnknownError);
    return -1;
  }

 private:
  enum class Phase { Idle, DataOut, DataIn, Ack };

  static constexpr uint32_t kFlashBase = 0x10000000;
  static constexpr uint32_t kFlashLimit = 0x11000000;

  static void put32(uint8_t* out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[i] = static_cast<uint8_t>(v >> (8 * i));
  }
  static uint32_t get32(const uint8_t* in) {
    return static_cast<uint32_t>(in[0]) | (static_cast<uint32_t>(in[1]) << 8) |
           (static_cast<uint32_t>(in[2]) << 16) | (static_cast<uint32_t>(in[3]) << 24);
  }

  // Counts the call and says whether the Computer is still on the bus.
  bool present() {
    ++calls;
    if (unplugAfterCalls >= 0 && calls > unplugAfterCalls) return false;
    return !gone_;
  }

  // The pipe stalls and the ROM remembers why, until an interface reset.
  void fail(uint32_t code) {
    stalled_ = true;
    statusCode_ = code;
    phase_ = Phase::Idle;
  }
  bool protocolError(uint32_t code) {
    fail(code);
    return false;
  }

  void finishCommand() {
    statusCode_ = cards::picoboot::kOk;
    phase_ = Phase::Idle;
  }

  // The card's byte for a flash address. A smaller card repeats itself through the window.
  uint8_t& cell(uint32_t address) { return flash[(address - kFlashBase) % flash.size()]; }
  uint8_t readByte(uint32_t address) {
    return flash.empty() ? emptySlotByte : cell(address);
  }

  void applyWrite() {
    if (command_ != cards::picoboot::kWrite || flash.empty()) return;
    // Flash can only clear bits, so writing without erasing leaves the AND of old and new.
    for (uint32_t i = 0; i < size_; ++i) cell(address_ + i) &= pending_[i];
    if (flipBitAt >= address_ && flipBitAt - address_ < size_) cell(flipBitAt) ^= 0x01;
  }

  bool startCommand(const uint8_t* in) {
    namespace pb = cards::picoboot;
    const int index = commandsSeen_++;
    token_ = get32(in + 4);
    command_ = in[8];
    statusToken_ = token_;
    statusCommand_ = command_;
    if (index == refuseCommand) return protocolError(refuseCode);

    const uint8_t argBytes = in[9];
    const uint32_t transfer = get32(in + 12);
    address_ = get32(in + 16);
    size_ = get32(in + 20);

    if (get32(in) != pb::kMagic) return protocolError(pb::kUnknownCommand);
    uint8_t wantArgBytes = 0;
    bool hasRange = true;
    bool hasData = false;
    switch (command_) {
      case pb::kExitXip: wantArgBytes = 0; hasRange = false; break;
      case pb::kFlashErase: wantArgBytes = 8; break;
      case pb::kWrite: wantArgBytes = 8; hasData = true; break;
      case pb::kRead: wantArgBytes = 8; hasData = true; break;
      case pb::kReboot: wantArgBytes = 12; hasRange = false; break;
      case pb::kExclusiveAccess: wantArgBytes = 1; hasRange = false; break;
      default: return protocolError(pb::kUnknownCommand);
    }
    if (argBytes != wantArgBytes) return protocolError(pb::kInvalidCommandLength);
    // Write and Read carry exactly as many data bytes as their size argument says.
    if (transfer != (hasData ? size_ : 0)) return protocolError(pb::kInvalidTransferLength);
    if (hasRange) {
      const uint64_t end = static_cast<uint64_t>(address_) + size_;
      if (size_ == 0 || address_ < kFlashBase || end > kFlashLimit) {
        return protocolError(pb::kInvalidAddress);
      }
      const bool erase = command_ == pb::kFlashErase;
      if ((erase && (address_ % 4096 != 0 || size_ % 4096 != 0)) ||
          (command_ == pb::kWrite && address_ % 256 != 0)) {
        return protocolError(pb::kBadAlignment);
      }
    }
    if (strictXip && inXip_ && (command_ == pb::kFlashErase || command_ == pb::kWrite)) {
      return protocolError(pb::kUnknownError);
    }

    log.push_back({command_, token_, hasRange ? address_ : 0, hasRange ? size_ : 0});
    switch (command_) {
      case pb::kExitXip:
        inXip_ = false;
        break;
      case pb::kFlashErase:
        inXip_ = false;
        if (!flash.empty()) {
          for (uint32_t i = 0; i < size_; ++i) cell(address_ + i) = 0xFF;
        }
        break;
      case pb::kReboot:
        rebooted = true;
        rebootDelayMs = get32(in + 24);
        if (!rebootAnswers) gone_ = true;
        break;
      default:
        break;
    }
    pending_.clear();
    offset_ = 0;
    remaining_ = hasData ? size_ : 0;
    if (remaining_ == 0) {
      phase_ = Phase::Ack;
    } else {
      phase_ = command_ == pb::kRead ? Phase::DataIn : Phase::DataOut;
    }
    return true;
  }

  Phase phase_ = Phase::Idle;
  bool stalled_ = false;
  bool inXip_ = true;
  bool busy_ = false;  // An erase that will never finish.
  bool gone_ = false;  // Rebooted away.
  int commandsSeen_ = 0;

  // The command in progress.
  uint8_t command_ = 0;
  uint32_t token_ = 0;
  uint32_t address_ = 0;
  uint32_t size_ = 0;
  uint32_t remaining_ = 0;
  uint32_t offset_ = 0;
  std::vector<uint8_t> pending_;

  // What Get Status reports about the last command.
  uint32_t statusToken_ = 0;
  uint32_t statusCode_ = 0;
  uint8_t statusCommand_ = 0;
};

}  // namespace faketest
