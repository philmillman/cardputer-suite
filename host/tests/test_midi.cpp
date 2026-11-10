#include <vector>

#include "midi/ble_packet.h"
#include "midi/event.h"
#include "midi/parser.h"
#include "midi/spsc_queue.h"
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

// ---- BLE MIDI packets ----

namespace {

std::vector<Event> bleDecode(BleMidiDecoder& d, std::initializer_list<uint8_t> bytes) {
  std::vector<uint8_t> packet(bytes);
  std::vector<Event> out;
  d.decode(packet.data(), static_cast<int>(packet.size()),
           [](const Event& e, void* c) { static_cast<std::vector<Event>*>(c)->push_back(e); },
           &out);
  return out;
}

}  // namespace

TEST(ble_decode_single_note) {
  BleMidiDecoder d;
  const auto out = bleDecode(d, {0x80, 0x80, 0x92, 60, 100});
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0] == Event::noteOn(2, 60, 100));
}

TEST(ble_decode_several_messages_and_running_status) {
  BleMidiDecoder d;
  // A note, then a CC, then running status with a timestamp, then without one.
  const auto out = bleDecode(d, {0x81, 0x85, 0x90, 60, 100, 0x86, 0xB1, 74, 10, 0x87, 75, 20,
                                 76, 30});
  CHECK_EQ(out.size(), 4u);
  CHECK(out[0] == Event::noteOn(0, 60, 100));
  CHECK(out[1] == Event::cc(1, 74, 10));
  CHECK(out[2] == Event::cc(1, 75, 20));
  CHECK(out[3] == Event::cc(1, 76, 30));
}

TEST(ble_decode_realtime_between_messages) {
  BleMidiDecoder d;
  const auto out = bleDecode(d, {0x80, 0x80, 0xF8, 0x81, 0xC3, 5, 0x82, 0xFA});
  CHECK_EQ(out.size(), 3u);
  CHECK(out[0] == Event::realtime(kClock));
  CHECK(out[1].status == 0xC3 && out[1].d1 == 5);
  CHECK(out[2] == Event::realtime(kStart));
}

TEST(ble_decode_skips_sysex_across_packets) {
  BleMidiDecoder d;
  // SysEx starts, with a clock inside it.
  auto out = bleDecode(d, {0x80, 0x80, 0xF0, 0x01, 0x02, 0x81, 0xF8, 0x03});
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0] == Event::realtime(kClock));
  // It runs on into a second packet with no timestamp, ends, and a note follows.
  out = bleDecode(d, {0x80, 0x04, 0x05, 0x82, 0xF7, 0x83, 0x90, 64, 90});
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0] == Event::noteOn(0, 64, 90));
}

TEST(ble_decode_ignores_bad_header) {
  BleMidiDecoder d;
  CHECK(bleDecode(d, {0x40, 0x80, 0x90, 60, 100}).empty());
  CHECK(bleDecode(d, {0x90, 60, 100}).empty());  // no header at all
  CHECK(bleDecode(d, {}).empty());
}

TEST(ble_encode_round_trip) {
  BleMidiEncoder enc;
  enc.setMaxPacket(64);
  const Event events[] = {Event::noteOn(3, 60, 100), Event::realtime(kClock),
                          Event::cc(3, 1, 64), {0xD3, 40, 0}, Event::bend(3, -100),
                          Event::noteOff(3, 60)};
  for (const Event& e : events) CHECK(enc.add(e, 1000));
  CHECK_EQ(enc.data()[0], 0x80 | ((1000 >> 7) & 0x3F));
  CHECK_EQ(enc.data()[1], 0x80 | (1000 & 0x7F));
  BleMidiDecoder d;
  std::vector<Event> out;
  d.decode(enc.data(), enc.size(),
           [](const Event& e, void* c) { static_cast<std::vector<Event>*>(c)->push_back(e); },
           &out);
  CHECK_EQ(out.size(), 6u);
  for (size_t i = 0; i < out.size() && i < 6; ++i) CHECK(out[i] == events[i]);
}

TEST(ble_encode_fills_then_asks_for_a_new_packet) {
  BleMidiEncoder enc;  // 20 bytes: a header and four notes of 4 bytes, then no room
  for (int i = 0; i < 4; ++i) CHECK(enc.add(Event::noteOn(0, 60, 100), 5));
  CHECK_EQ(enc.size(), 17);
  CHECK(!enc.add(Event::noteOn(0, 61, 100), 5));
  CHECK_EQ(enc.size(), 17);
  // A clock is only 2 bytes, so it still fits.
  CHECK(enc.add(Event::realtime(kClock), 5));
  // A time with different high bits needs its own header.
  enc.clear();
  CHECK(enc.add(Event::noteOn(0, 60, 100), 100));
  CHECK(!enc.add(Event::noteOn(0, 61, 100), 200));
  // SysEx and system common are skipped, not refused.
  CHECK(enc.add({0xF2, 1, 2}, 100));
  CHECK_EQ(enc.size(), 5);
}
