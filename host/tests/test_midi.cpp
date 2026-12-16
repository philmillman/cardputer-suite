#include <cstring>

#include "midi/event.h"
#include "midi/parser.h"
#include "midi/spsc_queue.h"
#include "midi/sysex.h"
#include "test.h"

using namespace midi;

namespace {
int feedAll(StreamParser& p, std::initializer_list<uint8_t> bytes, Event* out) {
  int n = 0;
  Event e;
  for (uint8_t b : bytes) {
    if (p.feed(b, e)) out[n++] = e;
  }
  return n;
}
}  // namespace

TEST(parser_note_on) {
  StreamParser p;
  Event out[4];
  CHECK_EQ(feedAll(p, {0x92, 60, 100}, out), 1);
  CHECK(out[0] == Event::noteOn(2, 60, 100));
}

TEST(parser_running_status) {
  StreamParser p;
  Event out[4];
  CHECK_EQ(feedAll(p, {0x90, 60, 100, 62, 90, 64, 0}, out), 3);
  CHECK(out[1] == Event::noteOn(0, 62, 90));
  CHECK(out[2].isNoteOff());
}

TEST(parser_realtime_inside_message) {
  StreamParser p;
  Event out[4];
  CHECK_EQ(feedAll(p, {0x90, 0xF8, 60, 0xFA, 100}, out), 3);
  CHECK_EQ(out[0].status, kClock);
  CHECK_EQ(out[1].status, kStart);
  CHECK(out[2] == Event::noteOn(0, 60, 100));
}

TEST(parser_skips_sysex_and_stray_data) {
  StreamParser p;
  Event out[4];
  CHECK_EQ(feedAll(p, {60, 100, 0xF0, 1, 2, 3, 0xF7, 5, 0x91, 40, 50}, out), 1);
  CHECK(out[0] == Event::noteOn(1, 40, 50));
}

TEST(parser_single_data_byte_messages) {
  StreamParser p;
  Event out[4];
  CHECK_EQ(feedAll(p, {0xC3, 7, 8}, out), 2);  // running status on program change
  CHECK_EQ(out[0].d1, 7);
  CHECK_EQ(out[1].d1, 8);
}

TEST(usb_packet_round_trip) {
  uint8_t pkt[4];
  Event e = Event::bend(5, -1000);
  CHECK(encodeUsbPacket(e, pkt, 2));
  CHECK_EQ(pkt[0], 0x2E);
  Event out;
  uint8_t cable = 0;
  CHECK(decodeUsbPacket(pkt, out, &cable));
  CHECK(out == e);
  CHECK_EQ(cable, 2);
  CHECK_EQ(out.bendValue(), -1000);
}

TEST(usb_packet_realtime_and_sysex) {
  uint8_t pkt[4];
  CHECK(encodeUsbPacket(Event::realtime(kClock), pkt));
  CHECK_EQ(pkt[0], 0x0F);
  Event out;
  CHECK(decodeUsbPacket(pkt, out));
  CHECK_EQ(out.status, kClock);
  const uint8_t sysex[4] = {0x04, 0xF0, 1, 2};
  CHECK(!decodeUsbPacket(sysex, out));
}

TEST(usb_sysex_request_packets) {
  const uint8_t request[] = {0xF0, 0x7D, 0x00, 0x00, 0x1F, 0xF7};
  uint8_t packets[4 * 4] = {};
  CHECK_EQ(encodeUsbSysex(request, sizeof(request), packets, 4), 2);
  const uint8_t first[4] = {0x04, 0xF0, 0x7D, 0x00};
  const uint8_t second[4] = {0x07, 0x00, 0x1F, 0xF7};
  CHECK(std::memcmp(packets, first, 4) == 0);
  CHECK(std::memcmp(packets + 4, second, 4) == 0);
}

TEST(usb_sysex_round_trip) {
  uint8_t message[122] = {};
  message[0] = 0xF0;
  message[1] = 0x7D;
  message[2] = 0x00;
  message[3] = 0x00;
  message[4] = 0x0F;
  for (int i = 5; i < 121; ++i) message[i] = static_cast<uint8_t>(i);
  message[121] = 0xF7;

  uint8_t packets[midi::kMaxUsbSysexPackets * 4] = {};
  const int count = encodeUsbSysex(message, sizeof(message), packets, midi::kMaxUsbSysexPackets);
  CHECK_EQ(count, 41);

  SysexAssembler assembler;
  SysexFeed feed = SysexFeed::Ignored;
  for (int i = 0; i < count; ++i) {
    feed = assembler.feed(packets + i * 4);
    CHECK(feed == (i == count - 1 ? SysexFeed::Complete : SysexFeed::Partial));
  }
  CHECK_EQ(assembler.length(), static_cast<int>(sizeof(message)));
  CHECK(std::memcmp(assembler.data(), message, sizeof(message)) == 0);
}

TEST(usb_sysex_short_endings) {
  const uint8_t two[] = {0xF0, 0xF7};
  uint8_t packets[8] = {};
  CHECK_EQ(encodeUsbSysex(two, sizeof(two), packets, 2), 1);
  CHECK_EQ(packets[0], 0x06);
  SysexAssembler assembler;
  CHECK(assembler.feed(packets) == SysexFeed::Complete);
  CHECK_EQ(assembler.length(), 2);
  CHECK_EQ(assembler.data()[0], 0xF0);
  CHECK_EQ(assembler.data()[1], 0xF7);
}

TEST(usb_sysex_ignores_normal_packets_and_aborts_partial) {
  uint8_t note[4];
  CHECK(encodeUsbPacket(Event::noteOn(0, 60, 100), note));
  const uint8_t start[4] = {0x04, 0xF0, 0x01, 0x02};
  const uint8_t end[4] = {0x06, 0xF7, 0x00, 0x00};
  SysexAssembler assembler;
  CHECK(assembler.feed(note) == SysexFeed::Ignored);
  CHECK(assembler.feed(start) == SysexFeed::Partial);
  CHECK(assembler.feed(note) == SysexFeed::Ignored);
  CHECK(!assembler.active());
  CHECK(assembler.feed(end) == SysexFeed::Ignored);
}

TEST(bend_extremes_clamp) {
  CHECK_EQ(Event::bend(0, 0).bendValue(), 0);
  CHECK_EQ(Event::bend(0, 99999).bendValue(), 8191);
  CHECK_EQ(Event::bend(0, -99999).bendValue(), -8192);
}

TEST(spsc_queue_wraps_and_reports_full) {
  SpscQueue<int, 4> q;
  int v = 0;
  CHECK(!q.pop(v));
  for (int round = 0; round < 3; ++round) {
    for (int i = 0; i < 4; ++i) CHECK(q.push(i));
    CHECK(!q.push(99));
    for (int i = 0; i < 4; ++i) {
      CHECK(q.pop(v));
      CHECK_EQ(v, i);
    }
  }
}
