// The pretend Computer, and the PICOBOOT Session talking to it.
#include <cstring>
#include <vector>

#include "cards/picoboot.h"
#include "fake_picoboot.h"
#include "test.h"

using namespace cards::picoboot;
using faketest::FakeComputer;

namespace {

constexpr uint32_t kBase = 0x10000000;

std::vector<uint8_t> pattern(uint32_t size, uint8_t seed) {
  std::vector<uint8_t> v(size);
  for (uint32_t i = 0; i < size; ++i) v[i] = static_cast<uint8_t>(seed + i * 7);
  return v;
}

// A conversation that has done what every flash needs first.
bool ready(Session& s) { return s.reset() && s.exitXip(); }

// What Get Status says, asked directly so it doesn't depend on Session.
Status askStatus(FakeComputer& f) {
  uint8_t raw[kStatusBytes];
  Status st;
  CHECK(f.control(kRequestTypeIn, kRequestGetStatus, raw, kStatusBytes, 0));
  decodeStatus(raw, st);
  return st;
}

bool resetPipe(FakeComputer& f) {
  return f.control(kRequestTypeOut, kRequestInterfaceReset, nullptr, 0, 0);
}

// Sends a hand-built command and says whether the fake took it.
bool send(FakeComputer& f, const uint8_t* bytes) { return f.bulkOut(bytes, kCommandBytes, 0); }

// Sends a command that is wrong, and checks it stalled with `code`.
void expectRefused(FakeComputer& f, const uint8_t* bytes, uint32_t code) {
  CHECK(!send(f, bytes));
  CHECK(f.stalled());
  CHECK_EQ(askStatus(f).code, code);
  CHECK_EQ(f.log.size(), 0u);
}

}  // namespace

TEST(cards_fake_round_trip) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  const auto data = pattern(4096, 3);
  CHECK(s.erase(kBase, 4096));
  CHECK(s.write(kBase, data.data(), 4096));
  uint8_t back[4096];
  CHECK(s.read(kBase, back, 4096));
  CHECK(std::memcmp(back, data.data(), 4096) == 0);
  CHECK_EQ(s.lastStatus(), kOk);
  // The card holds it, and the erase reached its whole range.
  CHECK(std::memcmp(f.flash.data(), data.data(), 4096) == 0);
  CHECK_EQ(f.flash[4096], 0x00);
  CHECK(!f.stalled());
}

TEST(cards_fake_erase_range_and_small_reads) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(s.erase(kBase + 0x1000, 0x2000));
  uint8_t b[128];
  CHECK(s.read(kBase + 0xFC0, b, 128));
  for (int i = 0; i < 64; ++i) CHECK_EQ(b[i], 0x00);
  for (int i = 64; i < 128; ++i) CHECK_EQ(b[i], 0xFF);
  CHECK(s.read(kBase + 0x2FC0, b, 128));
  for (int i = 0; i < 64; ++i) CHECK_EQ(b[i], 0xFF);
  for (int i = 64; i < 128; ++i) CHECK_EQ(b[i], 0x00);
}

TEST(cards_fake_write_without_erase_ands) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(s.erase(kBase, 4096));
  const std::vector<uint8_t> first(256, 0xF0);
  const std::vector<uint8_t> second(256, 0x3C);
  CHECK(s.write(kBase, first.data(), 256));
  CHECK(s.write(kBase, second.data(), 256));
  CHECK_EQ(f.flash[0], 0x30);
  CHECK_EQ(f.flash[255], 0x30);
  CHECK_EQ(f.flash[256], 0xFF);
  // And on flash that was never erased, writing leaves nothing but zeros.
  CHECK(s.write(kBase + 0x2000, second.data(), 256));
  CHECK_EQ(f.flash[0x2000], 0x00);
}

TEST(cards_fake_aliasing_on_small_card) {
  FakeComputer f(2 * 1024 * 1024);
  Session s(f);
  CHECK(ready(s));
  const auto data = pattern(4096, 9);
  CHECK(s.erase(kBase, 4096));
  CHECK(s.write(kBase, data.data(), 4096));
  uint8_t back[4096];
  CHECK(s.read(kBase + 0x200000, back, 4096));
  CHECK(std::memcmp(back, data.data(), 4096) == 0);
  CHECK(s.read(kBase + 0xE00000, back, 4096));
  CHECK(std::memcmp(back, data.data(), 4096) == 0);
}

TEST(cards_fake_no_aliasing_on_big_card) {
  FakeComputer f(16 * 1024 * 1024);
  Session s(f);
  CHECK(ready(s));
  const auto data = pattern(4096, 9);
  CHECK(s.erase(kBase, 4096));
  CHECK(s.write(kBase, data.data(), 4096));
  uint8_t back[4096];
  CHECK(s.read(kBase + 0x200000, back, 4096));
  for (int i = 0; i < 4096; ++i) CHECK_EQ(back[i], 0x00);
  // The window ends where the 16MB does.
  CHECK(s.read(kBase + 0xFFF000, back, 4096));
  CHECK(!s.read(0x11000000, back, 4096));
  CHECK_EQ(s.lastStatus(), kInvalidAddress);
}

TEST(cards_fake_no_card_in_slot) {
  FakeComputer f(0);
  CHECK_EQ(f.cardBytes(), 0u);
  Session s(f);
  CHECK(ready(s));
  const auto data = pattern(256, 1);
  CHECK(s.erase(kBase, 4096));
  CHECK(s.write(kBase, data.data(), 256));
  uint8_t back[256];
  CHECK(s.read(kBase, back, 256));
  for (int i = 0; i < 256; ++i) CHECK_EQ(back[i], 0xFF);
  f.emptySlotByte = 0x5A;
  CHECK(s.read(kBase + 0x123400, back, 256));
  for (int i = 0; i < 256; ++i) CHECK_EQ(back[i], 0x5A);
  CHECK(f.flash.empty());
}

TEST(cards_fake_strict_xip_refuses_erase_first) {
  FakeComputer f;
  Session s(f);
  CHECK(s.reset());
  CHECK(!s.erase(kBase, 4096));
  CHECK(f.stalled());
  CHECK_EQ(s.lastStatus(), kUnknownError);
  CHECK_EQ(askStatus(f).code, kUnknownError);
  CHECK_EQ(askStatus(f).command, kFlashErase);
  CHECK_EQ(f.flash[0], 0x00);
  CHECK_EQ(f.count(kFlashErase), 0);
}

TEST(cards_fake_exit_xip_lasts_through_a_read) {
  // The ROM doesn't go back to run-in-place mode after a read, so one ExitXip does for
  // the whole conversation.
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(s.erase(kBase, 4096));
  uint8_t back[64];
  CHECK(s.read(kBase, back, 64));
  const std::vector<uint8_t> data(256, 0x11);
  CHECK(s.write(kBase, data.data(), 256));
  CHECK(!f.stalled());
  CHECK_EQ(f.flash[0], 0x11);
}

TEST(cards_fake_strict_xip_can_be_off) {
  FakeComputer f;
  f.strictXip = false;
  Session s(f);
  CHECK(s.erase(kBase, 4096));
  CHECK(!f.stalled());
  CHECK_EQ(f.flash[0], 0xFF);
}

TEST(cards_fake_exit_xip_lasts_through_a_reset) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(s.reset());
  CHECK(s.erase(kBase, 4096));
  CHECK(!f.stalled());
}

TEST(cards_fake_erase_hangs_on_an_empty_slot) {
  FakeComputer f(0);
  f.eraseHangs = true;
  Session s(f);
  CHECK(ready(s));
  CHECK(!s.erase(kBase, 4096, kFirstEraseTimeoutMs));
  // The ROM is still there and says it's still at it.
  CHECK(s.lastBusy());
  CHECK(askStatus(f).inProgress);
  // Nothing else gets through until a reset.
  CHECK(!s.exitXip());
  CHECK(s.reset());
  CHECK(!s.lastBusy());
  CHECK(s.exitXip());
  CHECK(!askStatus(f).inProgress);
}

TEST(cards_fake_a_refusal_is_not_busy) {
  FakeComputer f;
  f.refuseCommand = 1;
  f.refuseCode = kInvalidAddress;
  Session s(f);
  CHECK(ready(s));
  CHECK(!s.erase(kBase, 4096));
  CHECK(!s.lastBusy());
  CHECK_EQ(s.lastStatus(), kInvalidAddress);
}

TEST(cards_fake_reboot_says_whether_it_went_out) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(s.reboot());
  CHECK(f.rebooted);
  FakeComputer gone;
  gone.unplugAfterCalls = 0;
  Session t(gone);
  CHECK(!t.reboot());
}

TEST(cards_fake_bad_magic) {
  FakeComputer f;
  uint8_t c[kCommandBytes];
  encodeExitXip(1, c);
  c[0] ^= 0xFF;
  expectRefused(f, c, kUnknownCommand);
}

TEST(cards_fake_unknown_id_wins_over_arg_size) {
  FakeComputer f;
  uint8_t c[kCommandBytes];
  encodeExitXip(1, c);
  c[8] = 0x7E;
  c[9] = 3;
  expectRefused(f, c, kUnknownCommand);
}

TEST(cards_fake_bad_arg_size) {
  const uint8_t ids[] = {kExitXip, kFlashErase, kWrite, kRead, kReboot, kExclusiveAccess};
  for (uint8_t id : ids) {
    FakeComputer f;
    uint8_t c[kCommandBytes];
    encodeExitXip(1, c);
    c[8] = id;
    c[9] = 7;  // Right for none of them.
    expectRefused(f, c, kInvalidCommandLength);
  }
}

TEST(cards_fake_bad_transfer_length) {
  {
    // An erase has no data.
    FakeComputer f;
    uint8_t c[kCommandBytes];
    encodeFlashErase(1, kBase, 4096, c);
    c[12] = 1;
    expectRefused(f, c, kInvalidTransferLength);
  }
  {
    // A write's data must match its size.
    FakeComputer f;
    uint8_t c[kCommandBytes];
    encodeWrite(1, kBase, 4096, c);
    c[13] = 0x20;
    expectRefused(f, c, kInvalidTransferLength);
  }
  {
    FakeComputer f;
    uint8_t c[kCommandBytes];
    encodeRead(1, kBase, 4096, c);
    c[12] = 0;
    c[13] = 0;
    expectRefused(f, c, kInvalidTransferLength);
  }
  {
    FakeComputer f;
    uint8_t c[kCommandBytes];
    encodeExitXip(1, c);
    c[12] = 4;
    expectRefused(f, c, kInvalidTransferLength);
  }
}

TEST(cards_fake_address_outside_flash) {
  struct Case {
    uint32_t address;
    uint32_t size;
  };
  const Case cases[] = {
      {0x0FFFF000, 4096},   // Below it.
      {0x11000000, 4096},   // Just past it.
      {0x10FFF000, 8192},   // Starts inside, ends outside.
      {kBase, 0},           // Nothing at all.
      {0xFFFFF000, 0x2000}, // Wraps round 32 bits.
  };
  for (const Case& k : cases) {
    FakeComputer f;
    f.strictXip = false;
    uint8_t c[kCommandBytes];
    encodeFlashErase(1, k.address, k.size, c);
    expectRefused(f, c, kInvalidAddress);
  }
}

TEST(cards_fake_misaligned_erase_and_write) {
  {
    FakeComputer f;
    Session s(f);
    CHECK(ready(s));
    CHECK(!s.erase(kBase + 0x100, 4096));
    CHECK_EQ(s.lastStatus(), kBadAlignment);
    CHECK(f.stalled());
  }
  {
    FakeComputer f;
    Session s(f);
    CHECK(ready(s));
    CHECK(!s.erase(kBase, 4096 + 256));
    CHECK_EQ(s.lastStatus(), kBadAlignment);
  }
  {
    FakeComputer f;
    Session s(f);
    CHECK(ready(s));
    const std::vector<uint8_t> data(256, 0);
    CHECK(!s.write(kBase + 0x80, data.data(), 256));
    CHECK_EQ(s.lastStatus(), kBadAlignment);
  }
  {
    // A write needs 256, not 4096, and its size is not checked for alignment here.
    FakeComputer f;
    Session s(f);
    CHECK(ready(s));
    const std::vector<uint8_t> data(256, 0);
    CHECK(s.write(kBase + 0x100, data.data(), 256));
  }
}

TEST(cards_fake_session_surfaces_codes) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(!s.erase(0x20000000, 4096));
  CHECK_EQ(s.lastStatus(), kInvalidAddress);
  CHECK(s.reset());
  CHECK_EQ(s.lastStatus(), kOk);
  CHECK(s.exitXip());
  CHECK(s.erase(kBase, 4096));
  CHECK_EQ(s.lastStatus(), kOk);
}

TEST(cards_fake_stall_lasts_until_reset) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(!s.erase(kBase + 1, 4096));
  CHECK(f.stalled());
  uint8_t c[kCommandBytes];
  encodeExitXip(9, c);
  uint8_t in[64];
  CHECK(!send(f, c));
  CHECK_EQ(f.bulkIn(in, 64, 0), -1);
  CHECK(!s.exitXip());
  CHECK(f.stalled());
  // Get Status still answers, with the code that stalled it.
  CHECK_EQ(askStatus(f).code, kBadAlignment);
  CHECK_EQ(f.resets, 1);  // Only Session's own reset so far.
  CHECK(resetPipe(f));
  CHECK_EQ(f.resets, 2);
  CHECK(!f.stalled());
  CHECK(s.exitXip());
}

TEST(cards_fake_other_control_requests_fail) {
  FakeComputer f;
  uint8_t buf[kStatusBytes];
  CHECK(!f.control(0x40, kRequestInterfaceReset, nullptr, 0, 0));
  CHECK(!f.control(kRequestTypeOut, 0x43, nullptr, 0, 0));
  CHECK(!f.control(kRequestTypeIn, kRequestGetStatus, buf, 8, 0));
  CHECK(!f.control(kRequestTypeIn, kRequestInterfaceReset, buf, kStatusBytes, 0));
  CHECK(!f.stalled());
}

TEST(cards_fake_status_layout) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  CHECK(s.erase(kBase, 4096));
  uint8_t raw[kStatusBytes];
  CHECK(f.control(kRequestTypeIn, kRequestGetStatus, raw, kStatusBytes, 0));
  CHECK_EQ(raw[0], 2);  // Reset is not a command, so the erase is the second.
  CHECK_EQ(raw[1] | raw[2] | raw[3], 0);
  CHECK_EQ(raw[4] | raw[5] | raw[6] | raw[7], 0);
  CHECK_EQ(raw[8], kFlashErase);
  CHECK_EQ(raw[9], 0);
  for (int i = 10; i < 16; ++i) CHECK_EQ(raw[i], 0);
}

TEST(cards_fake_refuse_command) {
  FakeComputer f;
  f.refuseCommand = 1;
  f.refuseCode = kInvalidAddress;
  Session s(f);
  CHECK(s.reset());
  CHECK(s.exitXip());
  CHECK(!s.erase(kBase, 4096));
  CHECK_EQ(s.lastStatus(), kInvalidAddress);
  CHECK(f.stalled());
  CHECK_EQ(f.log.size(), 1u);
  CHECK_EQ(f.count(kExitXip), 1);
  CHECK_EQ(f.count(kFlashErase), 0);
  CHECK_EQ(f.flash[0], 0x00);
  // The next command is fine once the pipe is reset.
  CHECK(s.reset());
  CHECK(s.exitXip());
  CHECK(s.erase(kBase, 4096));
  CHECK_EQ(f.flash[0], 0xFF);
}

TEST(cards_fake_unplug_mid_write) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));      // Calls 1 to 3.
  CHECK(s.erase(kBase, 4096));  // 4 and 5.
  f.unplugAfterCalls = 6;       // The write's command gets through, its data doesn't.
  const std::vector<uint8_t> data(256, 0x42);
  CHECK(!s.write(kBase, data.data(), 256));
  CHECK_EQ(s.lastStatus(), kUnknownError);
  CHECK_EQ(f.flash[0], 0xFF);
  CHECK_EQ(f.count(kWrite), 1);
  CHECK(!s.reset());
  CHECK(!resetPipe(f));
  CHECK_EQ(f.calls, 10);
}

TEST(cards_fake_unplug_at_once) {
  FakeComputer f;
  f.unplugAfterCalls = 0;
  Session s(f);
  CHECK(!s.reset());
  CHECK(!s.exitXip());
  CHECK_EQ(s.lastStatus(), kUnknownError);
  CHECK_EQ(f.log.size(), 0u);
}

TEST(cards_fake_flip_bit) {
  FakeComputer f;
  f.flipBitAt = kBase + 0x1010;
  Session s(f);
  CHECK(ready(s));
  CHECK(s.erase(kBase, 0x2000));
  const auto data = pattern(256, 0x40);
  CHECK(s.write(kBase + 0x1000, data.data(), 256));
  CHECK_EQ(f.flash[0x1010], data[0x10] ^ 0x01);
  for (int i = 0; i < 256; ++i) {
    if (i != 0x10) CHECK_EQ(f.flash[0x1000 + i], data[i]);
  }
  // A write elsewhere is clean.
  CHECK(s.write(kBase + 0x100, data.data(), 256));
  CHECK(std::memcmp(&f.flash[0x100], data.data(), 256) == 0);
}

TEST(cards_fake_reboot_without_ack) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  s.reboot(250);
  CHECK(f.rebooted);
  CHECK_EQ(f.rebootDelayMs, 250u);
  CHECK_EQ(f.count(kReboot), 1);
  uint8_t c[kCommandBytes];
  uint8_t in[64];
  encodeExitXip(1, c);
  CHECK(!send(f, c));
  CHECK_EQ(f.bulkIn(in, 64, 0), -1);
  CHECK(!resetPipe(f));
  uint8_t raw[kStatusBytes];
  CHECK(!f.control(kRequestTypeIn, kRequestGetStatus, raw, kStatusBytes, 0));
  CHECK(!s.exitXip());
}

TEST(cards_fake_reboot_with_ack) {
  FakeComputer f;
  f.rebootAnswers = true;
  uint8_t c[kCommandBytes];
  encodeReboot(1, 0, kRebootStack, 500, c);
  CHECK(send(f, c));
  CHECK(f.rebooted);
  CHECK_EQ(f.rebootDelayMs, 500u);
  uint8_t in[64];
  CHECK_EQ(f.bulkIn(in, 64, 0), 0);
  // Then it is gone.
  CHECK_EQ(f.bulkIn(in, 64, 0), -1);
  CHECK(!send(f, c));
  CHECK(!resetPipe(f));
  CHECK_EQ(f.log.size(), 1u);
}

TEST(cards_fake_reboot_through_session_with_ack) {
  FakeComputer f;
  f.rebootAnswers = true;
  Session s(f);
  CHECK(s.reset());
  s.reboot();
  CHECK(f.rebooted);
  CHECK_EQ(f.rebootDelayMs, 500u);
  CHECK_EQ(f.calls, 3);
  CHECK(!s.exitXip());
}

TEST(cards_fake_read_ack_is_one_byte) {
  uint8_t c[kCommandBytes];
  uint8_t in[256];
  const uint8_t two[2] = {0, 0};
  const uint8_t one[1] = {0};
  encodeRead(1, kBase, 128, c);
  {
    FakeComputer f;
    CHECK(send(f, c));
    CHECK_EQ(f.bulkIn(in, 128, 0), 128);
    CHECK(!f.bulkOut(two, 2, 0));
    CHECK(f.stalled());
  }
  {
    FakeComputer f;
    CHECK(send(f, c));
    CHECK_EQ(f.bulkIn(in, 128, 0), 128);
    CHECK(!f.bulkOut(one, 0, 0));
    CHECK(f.stalled());
  }
  {
    FakeComputer f;
    CHECK(send(f, c));
    CHECK_EQ(f.bulkIn(in, 128, 0), 128);
    CHECK(f.bulkOut(one, 1, 0));
    CHECK(!f.stalled());
    CHECK_EQ(f.count(kRead), 1);
    // Idle again, so a bulk in now is out of sequence.
    CHECK_EQ(f.bulkIn(in, 64, 0), -1);
    CHECK(f.stalled());
  }
  {
    // The ack can't be skipped: the next command is not a command during it.
    FakeComputer f;
    CHECK(send(f, c));
    CHECK_EQ(f.bulkIn(in, 128, 0), 128);
    CHECK(!send(f, c));
    CHECK(f.stalled());
  }
  {
    // And a Read is not acknowledged with an empty IN packet.
    FakeComputer f;
    CHECK(send(f, c));
    CHECK_EQ(f.bulkIn(in, 128, 0), 128);
    CHECK_EQ(f.bulkIn(in, 64, 0), -1);
    CHECK(f.stalled());
  }
}

TEST(cards_fake_read_in_pieces) {
  FakeComputer f;
  for (size_t i = 0; i < 256; ++i) f.flash[i] = static_cast<uint8_t>(i);
  uint8_t c[kCommandBytes];
  encodeRead(1, kBase, 256, c);
  CHECK(send(f, c));
  uint8_t in[512];
  CHECK_EQ(f.bulkIn(in, 64, 0), 64);
  CHECK_EQ(in[63], 63);
  CHECK_EQ(f.bulkIn(in + 64, 64, 0), 64);
  CHECK_EQ(in[64], 64);
  // A bigger buffer than what is left gets only what is left.
  CHECK_EQ(f.bulkIn(in + 128, 512 - 128, 0), 128);
  CHECK_EQ(in[255], 255);
  const uint8_t zero = 0;
  CHECK(f.bulkOut(&zero, 1, 0));
  CHECK(!f.stalled());
}

TEST(cards_fake_read_capacity_must_be_packets) {
  const int bad[] = {0, 100, 32, -64};
  for (int capacity : bad) {
    FakeComputer f;
    uint8_t c[kCommandBytes];
    encodeRead(1, kBase, 128, c);
    CHECK(send(f, c));
    uint8_t in[256];
    CHECK_EQ(f.bulkIn(in, capacity, 0), -1);
    CHECK(f.stalled());
  }
}

TEST(cards_fake_data_phase_is_strict) {
  uint8_t c[kCommandBytes];
  uint8_t data[512] = {};
  encodeWrite(1, kBase, 256, c);
  {
    // Any chunking is fine as long as the total comes to the size.
    FakeComputer f;
    f.strictXip = false;
    CHECK(send(f, c));
    CHECK(f.bulkOut(data, 100, 0));
    CHECK(f.bulkOut(data, 1, 0));
    CHECK(f.bulkOut(data, 155, 0));
    uint8_t in[64];
    CHECK_EQ(f.bulkIn(in, 64, 0), 0);
    CHECK_EQ(f.count(kWrite), 1);
  }
  {
    FakeComputer f;
    f.strictXip = false;
    CHECK(send(f, c));
    CHECK(!f.bulkOut(data, 257, 0));
    CHECK(f.stalled());
    CHECK_EQ(askStatus(f).code, kInvalidTransferLength);
  }
  {
    FakeComputer f;
    f.strictXip = false;
    CHECK(send(f, c));
    CHECK(f.bulkOut(data, 200, 0));
    CHECK(!f.bulkOut(data, 57, 0));
    CHECK(f.stalled());
  }
  {
    // The ack comes before the data is all in.
    FakeComputer f;
    f.strictXip = false;
    CHECK(send(f, c));
    CHECK(f.bulkOut(data, 200, 0));
    uint8_t in[64];
    CHECK_EQ(f.bulkIn(in, 64, 0), -1);
    CHECK(f.stalled());
    CHECK_EQ(f.flash[0], 0x00);
  }
  {
    // A write takes effect only when all its data is in.
    FakeComputer f;
    f.strictXip = false;
    Session s(f);
    CHECK(s.erase(kBase, 4096));
    CHECK(send(f, c));
    CHECK(f.bulkOut(data, 255, 0));
    CHECK_EQ(f.flash[0], 0xFF);
    CHECK(f.bulkOut(data, 1, 0));
    CHECK_EQ(f.flash[0], 0x00);
  }
}

TEST(cards_fake_out_of_sequence) {
  uint8_t c[kCommandBytes];
  uint8_t in[64];
  encodeExitXip(1, c);
  {
    FakeComputer f;
    CHECK_EQ(f.bulkIn(in, 64, 0), -1);
    CHECK(f.stalled());
  }
  {
    // A command of the wrong length.
    FakeComputer f;
    CHECK(!f.bulkOut(c, 31, 0));
    CHECK(f.stalled());
    CHECK_EQ(askStatus(f).code, kInvalidCommandLength);
  }
  {
    // A second command before the first is acknowledged.
    FakeComputer f;
    CHECK(send(f, c));
    CHECK(!send(f, c));
    CHECK(f.stalled());
  }
  {
    // The ack is an IN packet, not an OUT one, for anything but a Read.
    FakeComputer f;
    CHECK(send(f, c));
    const uint8_t zero = 0;
    CHECK(!f.bulkOut(&zero, 1, 0));
    CHECK(f.stalled());
  }
}

TEST(cards_fake_log_and_count) {
  FakeComputer f;
  Session s(f);
  CHECK(ready(s));
  const auto data = pattern(512, 5);
  CHECK(s.erase(kBase + 0x2000, 0x3000));
  CHECK(s.write(kBase + 0x2000, data.data(), 512));
  CHECK(s.write(kBase + 0x2100, data.data(), 256));
  uint8_t back[64];
  CHECK(s.read(kBase + 0x2000, back, 64));
  CHECK_EQ(f.log.size(), 5u);
  CHECK_EQ(f.log[0].command, kExitXip);
  CHECK_EQ(f.log[1].command, kFlashErase);
  CHECK_EQ(f.log[1].address, kBase + 0x2000);
  CHECK_EQ(f.log[1].size, 0x3000u);
  CHECK_EQ(f.log[2].command, kWrite);
  CHECK_EQ(f.log[2].size, 512u);
  CHECK_EQ(f.log[3].address, kBase + 0x2100);
  CHECK_EQ(f.log[4].command, kRead);
  CHECK_EQ(f.log[4].size, 64u);
  CHECK_EQ(f.count(kWrite), 2);
  CHECK_EQ(f.count(kFlashErase), 1);
  CHECK_EQ(f.count(kReboot), 0);
  // Tokens count up from the first command.
  CHECK_EQ(f.log[0].token, 1u);
  CHECK_EQ(f.log[1].token, 2u);
  CHECK_EQ(f.log[4].token, 5u);
  CHECK_EQ(f.resets, 1);
  CHECK(!f.rebooted);
  CHECK(f.calls > 0);
}

TEST(cards_fake_golden_bytes) {
  uint8_t c[kCommandBytes];

  encodeExitXip(1, c);
  const uint8_t exitXip[32] = {
      0x0B, 0xD1, 0x1F, 0x43,  // magic
      0x01, 0x00, 0x00, 0x00,  // token
      0x06, 0x00, 0x00, 0x00,  // id, arg bytes, pad
      0x00, 0x00, 0x00, 0x00,  // transfer length
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  };
  CHECK(std::memcmp(c, exitXip, 32) == 0);

  encodeFlashErase(2, 0x10000000, 0x10000, c);
  const uint8_t erase[32] = {
      0x0B, 0xD1, 0x1F, 0x43,
      0x02, 0x00, 0x00, 0x00,
      0x03, 0x08, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00,  // an erase sends no data
      0x00, 0x00, 0x00, 0x10,  // address
      0x00, 0x00, 0x01, 0x00,  // size
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  };
  CHECK(std::memcmp(c, erase, 32) == 0);

  encodeWrite(3, 0x10001000, 4096, c);
  const uint8_t write[32] = {
      0x0B, 0xD1, 0x1F, 0x43,
      0x03, 0x00, 0x00, 0x00,
      0x05, 0x08, 0x00, 0x00,
      0x00, 0x10, 0x00, 0x00,  // 4096 bytes follow
      0x00, 0x10, 0x00, 0x10,
      0x00, 0x10, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  };
  CHECK(std::memcmp(c, write, 32) == 0);

  encodeRead(4, 0x10000000, 4096, c);
  const uint8_t read[32] = {
      0x0B, 0xD1, 0x1F, 0x43,
      0x04, 0x00, 0x00, 0x00,
      0x84, 0x08, 0x00, 0x00,
      0x00, 0x10, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x10,
      0x00, 0x10, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  };
  CHECK(std::memcmp(c, read, 32) == 0);

  encodeReboot(5, 0, 0x20042000, 500, c);
  const uint8_t reboot[32] = {
      0x0B, 0xD1, 0x1F, 0x43,
      0x05, 0x00, 0x00, 0x00,
      0x02, 0x0C, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00,  // pc
      0x00, 0x20, 0x04, 0x20,  // sp
      0xF4, 0x01, 0x00, 0x00,  // delay
      0x00, 0x00, 0x00, 0x00,
  };
  CHECK(std::memcmp(c, reboot, 32) == 0);
}

TEST(cards_fake_golden_bytes_are_accepted) {
  // The hand-written commands are what the fake takes for good, too.
  FakeComputer f;
  const uint8_t exitXip[32] = {0x0B, 0xD1, 0x1F, 0x43, 0x01, 0, 0, 0, 0x06};
  CHECK(send(f, exitXip));
  uint8_t in[64];
  CHECK_EQ(f.bulkIn(in, 64, 0), 0);
  CHECK(!f.stalled());
  const uint8_t erase[32] = {0x0B, 0xD1, 0x1F, 0x43, 0x02, 0, 0, 0, 0x03, 0x08, 0, 0,
                             0,    0,    0,    0,    0,    0, 0, 0x10, 0, 0, 0x01, 0};
  CHECK(send(f, erase));
  CHECK_EQ(f.bulkIn(in, 64, 0), 0);
  CHECK_EQ(f.flash[0], 0xFF);
  CHECK_EQ(f.flash[0xFFFF], 0xFF);
  CHECK_EQ(f.flash[0x10000], 0x00);
}
