// CardWriter against a pretend Computer: what ends up on the card, what it refuses to
// start, and how each kind of failure is told apart.
#include <cstring>
#include <vector>

#include "cards/card_writer.h"
#include "cards/io.h"
#include "cards/picoboot.h"
#include "cards/uf2.h"
#include "fake_picoboot.h"
#include "test.h"
#include "uf2_builder.h"

using namespace cards;

namespace {

constexpr uint32_t kMb = 1024 * 1024;

struct Seen {
  WritePhase phase;
  uint32_t done;
  uint32_t total;
};

struct Recorder : WriteObserver {
  std::vector<Seen> seen;
  void onWriteProgress(WritePhase phase, uint32_t done, uint32_t total) override {
    seen.push_back({phase, done, total});
  }
  int count(WritePhase phase) const {
    int n = 0;
    for (const Seen& s : seen) n += s.phase == phase;
    return n;
  }
};

// Writes `file` to `computer` and gives back the result.
WriteResult writeFile(faketest::FakeComputer& computer, const std::vector<uint8_t>& file,
                      WriteObserver* observer = nullptr, bool restart = true) {
  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  CardWriter writer(computer, reader, observer);
  return writer.run(restart);
}

std::vector<uint8_t> uf2At(uint32_t address, const std::vector<uint8_t>& image) {
  return uf2test::Uf2File().image(address, image).bytes();
}

bool flashHas(const faketest::FakeComputer& computer, uint32_t offset,
              const std::vector<uint8_t>& bytes) {
  return std::memcmp(computer.flash.data() + offset, bytes.data(), bytes.size()) == 0;
}

bool flashIs(const faketest::FakeComputer& computer, uint32_t from, uint32_t to, uint8_t value) {
  for (uint32_t i = from; i < to; ++i) {
    if (computer.flash[i] != value) return false;
  }
  return true;
}

}  // namespace

TEST(cards_writer_small_firmware_lands_and_restarts) {
  faketest::FakeComputer computer;
  const std::vector<uint8_t> image = uf2test::pattern(5 * 4096, 1);
  const WriteResult result = writeFile(computer, uf2At(kFlashBase, image));
  CHECK(result.ok());
  CHECK(flashHas(computer, 0, image));
  CHECK(computer.rebooted);
  CHECK_EQ(computer.rebootDelayMs, 500);
  CHECK_EQ(computer.count(picoboot::kWrite), 5);
  CHECK_EQ(computer.count(picoboot::kFlashErase), 1);
  // Once before writing and once before reading it all back.
  CHECK_EQ(computer.resets, 2);
}

TEST(cards_writer_leaves_the_card_alone_past_the_firmware) {
  faketest::FakeComputer computer;
  const std::vector<uint8_t> image = uf2test::pattern(5 * 4096, 2);
  CHECK(writeFile(computer, uf2At(kFlashBase, image)).ok());
  // The old contents, which the pretend card starts with as zeros, are still there.
  CHECK(flashIs(computer, 5 * 4096, computer.cardBytes(), 0x00));
}

TEST(cards_writer_pads_a_part_filled_sector) {
  faketest::FakeComputer computer;
  // One page short of two sectors.
  const std::vector<uint8_t> image = uf2test::pattern(2 * 4096 - 256, 3);
  CHECK(writeFile(computer, uf2At(kFlashBase, image)).ok());
  CHECK(flashHas(computer, 0, image));
  CHECK(flashIs(computer, 2 * 4096 - 256, 2 * 4096, 0xFF));
  CHECK(flashIs(computer, 2 * 4096, 3 * 4096, 0x00));
}

TEST(cards_writer_erases_in_64k_runs) {
  faketest::FakeComputer computer;
  const std::vector<uint8_t> image = uf2test::pattern(200 * 1024, 4);
  CHECK(writeFile(computer, uf2At(kFlashBase, image)).ok());
  CHECK(flashHas(computer, 0, image));
  // 64 + 64 + 64 + 8.
  CHECK_EQ(computer.count(picoboot::kFlashErase), 4);
  CHECK_EQ(computer.count(picoboot::kWrite), 50);
  uint32_t erased = 0;
  for (const auto& op : computer.log) {
    if (op.command == picoboot::kFlashErase) erased += op.size;
  }
  CHECK_EQ(erased, 200 * 1024);
}

TEST(cards_writer_skips_runs_the_firmware_skips) {
  faketest::FakeComputer computer;
  const std::vector<uint8_t> low = uf2test::pattern(4096, 5);
  const std::vector<uint8_t> high = uf2test::pattern(8192, 6);
  const std::vector<uint8_t> file =
      uf2test::Uf2File().image(kFlashBase, low).image(kFlashBase + 300 * 1024, high).bytes();
  CHECK(writeFile(computer, file).ok());
  CHECK(flashHas(computer, 0, low));
  CHECK(flashHas(computer, 300 * 1024, high));
  // The first run is erased whole, since the firmware goes on past it. The runs with
  // nothing in them aren't touched.
  CHECK(flashIs(computer, 4096, 65536, 0xFF));
  CHECK(flashIs(computer, 65536, 256 * 1024, 0x00));
  // The run holding the second piece is erased from its start to the firmware's end.
  CHECK(flashIs(computer, 256 * 1024, 300 * 1024, 0xFF));
  CHECK(flashIs(computer, 300 * 1024 + 8192, 320 * 1024, 0x00));
}

TEST(cards_writer_firmware_that_starts_partway_in) {
  faketest::FakeComputer computer;
  const std::vector<uint8_t> image = uf2test::pattern(3 * 4096, 7);
  const uint32_t offset = kMb + 4096;
  CHECK(writeFile(computer, uf2At(kFlashBase + offset, image)).ok());
  CHECK(flashHas(computer, offset, image));
  CHECK(flashIs(computer, 0, offset, 0x00));
  CHECK(flashIs(computer, offset + 3 * 4096, computer.cardBytes(), 0x00));
}

TEST(cards_writer_bad_file_sends_nothing) {
  faketest::FakeComputer computer;
  std::vector<uint8_t> file = uf2At(kFlashBase, uf2test::pattern(4096, 8));
  uf2test::poke32(file, 3, 28, 0x12345678);  // some other chip's family
  const WriteResult result = writeFile(computer, file);
  CHECK(result.error == WriteError::File);
  CHECK(result.fileError == Uf2Error::Family);
  CHECK_EQ(computer.calls, 0);
  CHECK(!computer.rebooted);
}

TEST(cards_writer_empty_slot_is_caught_after_one_sector) {
  for (const uint8_t reads : {uint8_t{0xFF}, uint8_t{0x00}}) {
    faketest::FakeComputer computer(0);
    computer.emptySlotByte = reads;
    const WriteResult result = writeFile(computer, uf2At(kFlashBase, uf2test::pattern(40960, 9)));
    CHECK(result.error == WriteError::NoCard);
    CHECK_EQ(computer.count(picoboot::kWrite), 1);
    CHECK(!computer.rebooted);
  }
}

TEST(cards_writer_card_smaller_than_the_firmware) {
  const std::vector<uint8_t> file = uf2At(kFlashBase, uf2test::pattern(2 * kMb + 8192, 10));
  {
    faketest::FakeComputer computer(2 * kMb);
    const WriteResult result = writeFile(computer, file);
    CHECK(result.error == WriteError::TooSmall);
    CHECK_EQ(result.cardBytes, 2 * kMb);
    CHECK_EQ(computer.count(picoboot::kWrite), 1);
    CHECK(!computer.rebooted);
  }
  {
    faketest::FakeComputer computer(16 * kMb);
    CHECK(writeFile(computer, file).ok());
    CHECK(computer.rebooted);
  }
}

TEST(cards_writer_tells_a_4mb_card_from_a_2mb_one) {
  const std::vector<uint8_t> file = uf2At(kFlashBase, uf2test::pattern(4 * kMb + 4096, 11));
  faketest::FakeComputer four(4 * kMb);
  const WriteResult onFour = writeFile(four, file);
  CHECK(onFour.error == WriteError::TooSmall);
  CHECK_EQ(onFour.cardBytes, 4 * kMb);

  faketest::FakeComputer two(2 * kMb);
  const WriteResult onTwo = writeFile(two, file);
  CHECK(onTwo.error == WriteError::TooSmall);
  CHECK_EQ(onTwo.cardBytes, 2 * kMb);

  // Three megabytes fits a 4MB card, and the 2MB check mustn't mistake it.
  faketest::FakeComputer fits(4 * kMb);
  CHECK(writeFile(fits, uf2At(kFlashBase, uf2test::pattern(3 * kMb, 12))).ok());
}

TEST(cards_writer_bad_first_sector_is_not_called_an_empty_slot) {
  faketest::FakeComputer computer;
  computer.flipBitAt = kFlashBase + 100;
  const WriteResult result = writeFile(computer, uf2At(kFlashBase, uf2test::pattern(8192, 13)));
  CHECK(result.error == WriteError::Mismatch);
  CHECK_EQ(result.address, kFlashBase + 100);
  CHECK(!computer.rebooted);
}

TEST(cards_writer_bad_later_sector_fails_the_read_back) {
  faketest::FakeComputer computer;
  computer.flipBitAt = kFlashBase + 3 * 4096 + 17;
  Recorder recorder;
  const WriteResult result =
      writeFile(computer, uf2At(kFlashBase, uf2test::pattern(5 * 4096, 14)), &recorder);
  CHECK(result.error == WriteError::Mismatch);
  CHECK_EQ(result.address, kFlashBase + 3 * 4096 + 17);
  CHECK(!computer.rebooted);
  // It wrote everything before finding out.
  CHECK_EQ(computer.count(picoboot::kWrite), 5);
  CHECK(recorder.seen.back().phase == WritePhase::Failed);
}

TEST(cards_writer_cable_pulled_partway) {
  // Wherever the cable comes out, it's a link failure and never a restart.
  for (int calls = 0; calls < 60; ++calls) {
    faketest::FakeComputer computer;
    computer.unplugAfterCalls = calls;
    const WriteResult result = writeFile(computer, uf2At(kFlashBase, uf2test::pattern(8192, 15)));
    if (result.ok()) {
      // Only once every call it needed had already gone through.
      CHECK(flashHas(computer, 0, uf2test::pattern(8192, 15)));
      continue;
    }
    CHECK(result.error == WriteError::Link);
    CHECK(!computer.rebooted);
  }
}

TEST(cards_writer_reports_what_the_rom_refused) {
  faketest::FakeComputer computer;
  computer.refuseCommand = 2;  // exit, erase, then the first write
  computer.refuseCode = picoboot::kInvalidAddress;
  const WriteResult result = writeFile(computer, uf2At(kFlashBase, uf2test::pattern(8192, 16)));
  CHECK(result.error == WriteError::Link);
  CHECK_EQ(result.deviceStatus, picoboot::kInvalidAddress);
  CHECK_EQ(result.address, kFlashBase);
}

TEST(cards_writer_can_leave_the_computer_in_its_boot_rom) {
  faketest::FakeComputer computer;
  const std::vector<uint8_t> image = uf2test::pattern(4096, 17);
  CHECK(writeFile(computer, uf2At(kFlashBase, image), nullptr, false).ok());
  CHECK(flashHas(computer, 0, image));
  CHECK(!computer.rebooted);
}

TEST(cards_writer_restart_needs_no_answer) {
  for (const bool answers : {false, true}) {
    faketest::FakeComputer computer;
    computer.rebootAnswers = answers;
    CHECK(writeFile(computer, uf2At(kFlashBase, uf2test::pattern(4096, 18))).ok());
    CHECK(computer.rebooted);
  }
}

TEST(cards_writer_progress_runs_forward) {
  faketest::FakeComputer computer;
  Recorder recorder;
  CHECK(writeFile(computer, uf2At(kFlashBase, uf2test::pattern(6 * 4096, 19)), &recorder).ok());
  const WritePhase order[] = {WritePhase::Checking, WritePhase::Writing, WritePhase::Verifying,
                              WritePhase::Restarting, WritePhase::Done};
  size_t at = 0;
  uint32_t last = 0;
  for (const Seen& s : recorder.seen) {
    if (s.phase != order[at]) {
      ++at;
      last = 0;
      CHECK(at < sizeof(order) / sizeof(order[0]));
      CHECK(s.phase == order[at]);
    }
    CHECK(s.done >= last);
    last = s.done;
    if (s.phase == WritePhase::Writing || s.phase == WritePhase::Verifying) {
      CHECK_EQ(s.total, 6);
      CHECK(s.done <= s.total);
    }
  }
  CHECK(recorder.seen.back().phase == WritePhase::Done);
  // Start, then one for each sector.
  CHECK_EQ(recorder.count(WritePhase::Writing), 7);
  CHECK_EQ(recorder.count(WritePhase::Verifying), 7);
}

TEST(cards_writer_overwrites_an_old_firmware) {
  faketest::FakeComputer computer;
  CHECK(writeFile(computer, uf2At(kFlashBase, uf2test::pattern(100 * 1024, 20))).ok());
  // The Computer left the bus when it restarted, so the second write is to a fresh
  // conversation with the same card.
  faketest::FakeComputer again;
  again.flash = computer.flash;
  const std::vector<uint8_t> shorter = uf2test::pattern(40 * 1024, 21);
  CHECK(writeFile(again, uf2At(kFlashBase, shorter)).ok());
  CHECK(flashHas(again, 0, shorter));
  // What the longer firmware left past the new one's end is still there.
  const std::vector<uint8_t> old = uf2test::pattern(100 * 1024, 20);
  CHECK(std::memcmp(again.flash.data() + 40 * 1024, old.data() + 40 * 1024, 60 * 1024) == 0);
}

TEST(cards_writer_error_text_fits_a_toast) {
  for (const WriteError error : {WriteError::None, WriteError::File, WriteError::Link,
                                 WriteError::NoCard, WriteError::TooSmall, WriteError::Mismatch}) {
    const size_t length = std::strlen(writeErrorText(error));
    CHECK(length > 0);
    CHECK(length <= 39);
  }
}
