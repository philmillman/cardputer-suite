#include <cstring>

#include "cards/eightmu.h"
#include "test.h"

using namespace cards::eightmu;

namespace {

constexpr int kBankStart = 25;

Config sampleConfig() {
  Config c;
  c.major = 1;
  c.minor = 5;
  c.patch = 2;
  c.samd21 = true;
  c.ledFlash = true;
  c.ledFlashAccel = false;
  c.controllerFlip = true;
  c.midiThru = false;
  c.trsMode = 1;
  c.bankIndex = 3;
  for (int i = 0; i < kAnalogControls; ++i) {
    c.bank.usb[i] = {static_cast<uint8_t>(1 + i % 16), static_cast<uint8_t>(20 + i)};
    c.bank.trs[i] = {static_cast<uint8_t>(16 - i % 16), static_cast<uint8_t>(70 + i)};
  }
  for (int i = 0; i < kButtons; ++i) {
    c.bank.usbButtons[i] = {static_cast<uint8_t>(i + 1), static_cast<uint8_t>(i % 2),
                            static_cast<uint8_t>(36 + i), static_cast<uint8_t>(100 + i)};
    c.bank.trsButtons[i] = {static_cast<uint8_t>(i + 5), static_cast<uint8_t>((i + 1) % 2),
                            static_cast<uint8_t>(60 + i), static_cast<uint8_t>(110 + i)};
  }
  return c;
}

// The reply uses the layout from the 8mu's bankToBytes(): USB channels, USB CCs, TRS
// channels, TRS CCs.
void makeReply(const Config& c, uint8_t* out) {
  std::memset(out, 0, kConfigLength);
  out[0] = 0xF0;
  out[1] = 0x7D;
  out[2] = 0x00;
  out[3] = 0x00;
  out[4] = 0x0F;
  out[5] = c.deviceId;
  out[6] = c.major;
  out[7] = c.minor;
  out[8] = c.patch;
  out[9] = c.ledFlash ? 1 : 0;
  out[10] = c.ledFlashAccel ? 1 : 0;
  out[11] = c.controllerFlip ? 1 : 0;
  out[16] = c.midiThru ? 1 : 0;
  out[17] = c.trsMode;
  out[18] = c.samd21 ? 'S' : 0;
  out[19] = c.samd21 ? 'A' : 0;
  out[20] = c.samd21 ? 'M' : 0;
  out[21] = c.samd21 ? 'D' : 0;
  out[24] = c.bankIndex;
  uint8_t* bank = out + kBankStart;
  for (int i = 0; i < kAnalogControls; ++i) {
    bank[0 + i] = c.bank.usb[i].channel;
    bank[16 + i] = c.bank.usb[i].cc;
    bank[32 + i] = c.bank.trs[i].channel;
    bank[48 + i] = c.bank.trs[i].cc;
  }
  for (int i = 0; i < kButtons; ++i) {
    uint8_t* usb = bank + 64 + i * 4;
    uint8_t* trs = bank + 80 + i * 4;
    usb[0] = c.bank.usbButtons[i].channel;
    usb[1] = c.bank.usbButtons[i].mode;
    usb[2] = c.bank.usbButtons[i].paramA;
    usb[3] = c.bank.usbButtons[i].paramB;
    trs[0] = c.bank.trsButtons[i].channel;
    trs[1] = c.bank.trsButtons[i].mode;
    trs[2] = c.bank.trsButtons[i].paramA;
    trs[3] = c.bank.trsButtons[i].paramB;
  }
  out[kConfigLength - 1] = 0xF7;
}

}  // namespace

TEST(cards_eightmu_parse_reply) {
  const Config expected = sampleConfig();
  uint8_t reply[kConfigLength];
  makeReply(expected, reply);

  Config got;
  CHECK(parse(reply, sizeof(reply), got));
  CHECK_EQ(got.deviceId, kDeviceId);
  CHECK_EQ(got.major, 1);
  CHECK_EQ(got.minor, 5);
  CHECK_EQ(got.patch, 2);
  CHECK(got.samd21);
  CHECK(got.ledFlash);
  CHECK(!got.ledFlashAccel);
  CHECK(got.controllerFlip);
  CHECK(!got.midiThru);
  CHECK_EQ(got.trsMode, 1);
  CHECK_EQ(got.bankIndex, 3);
  CHECK(sameSettings(expected, got));
}

TEST(cards_eightmu_encode_uses_the_update_layout) {
  const Config config = sampleConfig();
  uint8_t message[kConfigLength] = {};
  CHECK_EQ(encode(config, message, sizeof(message)), kConfigLength);
  CHECK_EQ(message[0], 0xF0);
  CHECK_EQ(message[4], 0x0E);
  CHECK_EQ(message[5], kDeviceId);
  CHECK_EQ(message[6], 1);
  CHECK_EQ(message[7], 5);
  CHECK_EQ(message[8], 2);
  CHECK_EQ(message[9], 1);
  CHECK_EQ(message[10], 0);
  CHECK_EQ(message[11], 1);
  CHECK_EQ(message[16], 0);
  CHECK_EQ(message[17], 1);
  CHECK_EQ(message[24], 3);
  CHECK_EQ(message[kConfigLength - 1], 0xF7);

  const uint8_t* bank = message + kBankStart;
  // USB channels first, then TRS channels, then USB CCs, then TRS CCs.
  CHECK_EQ(bank[0], config.bank.usb[0].channel);
  CHECK_EQ(bank[16], config.bank.trs[0].channel);
  CHECK_EQ(bank[32], config.bank.usb[0].cc);
  CHECK_EQ(bank[48], config.bank.trs[0].cc);
  CHECK_EQ(bank[64], config.bank.usbButtons[0].channel);
  CHECK_EQ(bank[80], config.bank.trsButtons[0].channel);
}

TEST(cards_eightmu_update_message_reads_back) {
  const Config original = sampleConfig();
  uint8_t update[kConfigLength];
  CHECK_EQ(encode(original, update, sizeof(update)), kConfigLength);
  Config got;
  CHECK(parseUpdate(update, sizeof(update), got));
  CHECK(sameSettings(original, got));
  CHECK_EQ(got.bankIndex, original.bankIndex);

  uint8_t reply[kConfigLength];
  makeReply(original, reply);
  CHECK(!parseUpdate(reply, sizeof(reply), got));
}

TEST(cards_eightmu_round_trips_through_the_two_layouts) {
  const Config original = sampleConfig();
  uint8_t reply[kConfigLength];
  makeReply(original, reply);

  Config parsed;
  CHECK(parse(reply, sizeof(reply), parsed));
  uint8_t update[kConfigLength];
  CHECK_EQ(encode(parsed, update, sizeof(update)), kConfigLength);

  // Decode the update using the firmware's updateConfig offsets, then compare it with
  // what the parser read from the reply.
  const uint8_t* bank = update + kBankStart;
  for (int i = 0; i < kAnalogControls; ++i) {
    CHECK_EQ(bank[0 + i], original.bank.usb[i].channel);
    CHECK_EQ(bank[16 + i], original.bank.trs[i].channel);
    CHECK_EQ(bank[32 + i], original.bank.usb[i].cc);
    CHECK_EQ(bank[48 + i], original.bank.trs[i].cc);
  }
}

TEST(cards_eightmu_requests_and_program_change) {
  uint8_t requestBytes[8] = {};
  CHECK_EQ(request(requestBytes, sizeof(requestBytes)), 6);
  const uint8_t expectedRequest[] = {0xF0, 0x7D, 0x00, 0x00, 0x1F, 0xF7};
  CHECK(std::memcmp(requestBytes, expectedRequest, sizeof(expectedRequest)) == 0);
  CHECK_EQ(request(requestBytes, 5), 0);

  uint8_t program[3] = {};
  CHECK_EQ(programChange(7, program, sizeof(program)), 2);
  CHECK_EQ(program[0], 0xC0);
  CHECK_EQ(program[1], 7);
  CHECK_EQ(programChange(8, program, sizeof(program)), 0);
}

TEST(cards_eightmu_support_and_comparison) {
  Config config = sampleConfig();
  CHECK(support(config) == Support::Supported);
  config.minor = 4;
  CHECK(support(config) == Support::NeedsFirmware15);
  config.samd21 = false;
  CHECK(support(config) == Support::Supported);

  Config other = sampleConfig();
  CHECK(sameSettings(config, other));
  other.bank.usb[3].cc++;
  CHECK(!sameSettings(config, other));
  other = sampleConfig();
  other.bank.usbButtons[0].paramB++;
  CHECK(!sameSettings(config, other));
}

TEST(cards_eightmu_rejects_other_messages) {
  const Config config = sampleConfig();
  uint8_t reply[kConfigLength];
  makeReply(config, reply);
  Config parsed;
  CHECK(!parse(reply, sizeof(reply) - 1, parsed));

  uint8_t bad[kConfigLength];
  std::memcpy(bad, reply, sizeof(bad));
  bad[1] = 0x7C;
  CHECK(!parse(bad, sizeof(bad), parsed));

  std::memcpy(bad, reply, sizeof(bad));
  bad[4] = 0x0E;
  CHECK(!parse(bad, sizeof(bad), parsed));

  std::memcpy(bad, reply, sizeof(bad));
  bad[5] = 4;
  CHECK(!parse(bad, sizeof(bad), parsed));

  std::memcpy(bad, reply, sizeof(bad));
  bad[kConfigLength - 1] = 0;
  CHECK(!parse(bad, sizeof(bad), parsed));
}
