#include <cstring>
#include <vector>

#include "cards/io.h"
#include "cards/uf2.h"
#include "test.h"
#include "uf2_builder.h"

using namespace cards;
using namespace uf2test;

namespace {

constexpr uint32_t kBase = kFlashBase;

Uf2Error check(const std::vector<uint8_t>& file, Uf2Info& info) {
  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  return uf2Check(reader, info);
}

// Four consecutive pages, the base for the damaged files.
std::vector<uint8_t> goodFile() { return Uf2File().image(kBase, pattern(1024, 1)).bytes(); }

// Damages block 2 of a good file one way and expects `want` at block `block`.
void expectError(const std::vector<uint8_t>& file, Uf2Error want, uint32_t block) {
  Uf2Info info;
  CHECK(check(file, info) == want);
  CHECK_EQ(info.errorBlock, block);
}

// A reader that fails once it is asked to read at or past `failAt`.
class FailingReader : public Reader {
 public:
  FailingReader(const std::vector<uint8_t>& data, uint32_t failAt)
      : inner_(data.data(), static_cast<uint32_t>(data.size())), failAt_(failAt) {}
  uint32_t size() const override { return inner_.size(); }
  bool seek(uint32_t offset) override {
    position_ = offset;
    return inner_.seek(offset);
  }
  int read(uint8_t* out, int length) override {
    if (position_ >= failAt_) return -1;
    const int got = inner_.read(out, length);
    if (got > 0) position_ += static_cast<uint32_t>(got);
    return got;
  }

 private:
  MemoryReader inner_;
  uint32_t failAt_;
  uint32_t position_ = 0;
};

}  // namespace

TEST(cards_uf2_good_small_image) {
  const std::vector<uint8_t> file = Uf2File().image(kBase, pattern(1000, 2)).bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::None);
  CHECK_EQ(info.fileBlocks, 4);
  CHECK_EQ(info.dataBlocks, 4);
  CHECK_EQ(info.firstAddress, kBase);
  CHECK_EQ(info.endAddress, kBase + 1024);
  CHECK_EQ(info.sectors, 1);
}

TEST(cards_uf2_sparse_image) {
  const std::vector<uint8_t> a = pattern(256, 1), b = pattern(256, 2), c = pattern(256, 3),
                             d = pattern(256, 4), e = pattern(256, 5);
  const std::vector<uint8_t> file = Uf2File()
                                        .page(kBase + 0x000, a.data())
                                        .page(kBase + 0x100, b.data())
                                        .page(kBase + 0x5100, c.data())
                                        .page(kBase + 0x5F00, d.data())
                                        .page(kBase + 0x9000, e.data())
                                        .bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::None);
  CHECK_EQ(info.dataBlocks, 5);
  CHECK_EQ(info.firstAddress, kBase);
  CHECK_EQ(info.endAddress, kBase + 0x9100);
  CHECK_EQ(info.sectors, 3);

  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  Uf2Sectors sectors(reader);
  CHECK(sectors.rewind());
  uint8_t out[kSectorBytes];
  uint32_t address = 0;

  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kBase);
  CHECK(std::memcmp(out, a.data(), 256) == 0);
  CHECK(std::memcmp(out + 256, b.data(), 256) == 0);
  bool blank = true;
  for (uint32_t i = 512; i < kSectorBytes; ++i) blank = blank && out[i] == 0xFF;
  CHECK(blank);

  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kBase + 0x5000);
  blank = true;
  for (uint32_t i = 0; i < 0x100; ++i) blank = blank && out[i] == 0xFF;
  CHECK(blank);
  CHECK(std::memcmp(out + 0x100, c.data(), 256) == 0);
  blank = true;
  for (uint32_t i = 0x200; i < 0xF00; ++i) blank = blank && out[i] == 0xFF;
  CHECK(blank);
  CHECK(std::memcmp(out + 0xF00, d.data(), 256) == 0);

  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kBase + 0x9000);
  CHECK(std::memcmp(out, e.data(), 256) == 0);
  blank = true;
  for (uint32_t i = 256; i < kSectorBytes; ++i) blank = blank && out[i] == 0xFF;
  CHECK(blank);

  CHECK_EQ(sectors.next(address, out), 0);
  CHECK_EQ(sectors.next(address, out), 0);
}

TEST(cards_uf2_image_not_at_flash_base) {
  const uint32_t start = kBase + 0x20300;
  const std::vector<uint8_t> data = pattern(512, 6);
  const std::vector<uint8_t> file = Uf2File().image(start, data).bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::None);
  CHECK_EQ(info.firstAddress, start);
  CHECK_EQ(info.endAddress, start + 512);
  CHECK_EQ(info.sectors, 1);

  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  Uf2Sectors sectors(reader);
  uint8_t out[kSectorBytes];
  uint32_t address = 0;
  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kBase + 0x20000);
  CHECK(std::memcmp(out + 0x300, data.data(), 512) == 0);
  CHECK_EQ(out[0x2FF], 0xFF);
  CHECK_EQ(out[0x500], 0xFF);
  CHECK_EQ(sectors.next(address, out), 0);
}

TEST(cards_uf2_skipped_block_in_middle) {
  const std::vector<uint8_t> a = pattern(256, 1), b = pattern(256, 2);
  const std::vector<uint8_t> file =
      Uf2File().page(kBase, a.data()).skipped().page(kBase + 0x1000, b.data()).bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::None);
  CHECK_EQ(info.fileBlocks, 3);
  CHECK_EQ(info.dataBlocks, 2);
  CHECK_EQ(info.firstAddress, kBase);
  CHECK_EQ(info.endAddress, kBase + 0x1100);
  CHECK_EQ(info.sectors, 2);

  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  Uf2Sectors sectors(reader);
  uint8_t out[kSectorBytes];
  uint32_t address = 0;
  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kBase);
  CHECK(std::memcmp(out, a.data(), 256) == 0);
  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kBase + 0x1000);
  CHECK(std::memcmp(out, b.data(), 256) == 0);
  CHECK_EQ(sectors.next(address, out), 0);
}

TEST(cards_uf2_highest_legal_page) {
  const std::vector<uint8_t> data = pattern(256, 9);
  const std::vector<uint8_t> file = Uf2File().page(kFlashEnd - 256, data.data()).bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::None);
  CHECK_EQ(info.firstAddress, kFlashEnd - 256);
  CHECK_EQ(info.endAddress, kFlashEnd);
  CHECK_EQ(info.sectors, 1);

  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  Uf2Sectors sectors(reader);
  uint8_t out[kSectorBytes];
  uint32_t address = 0;
  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kFlashEnd - kSectorBytes);
  CHECK_EQ(out[0], 0xFF);
  CHECK(std::memcmp(out + kSectorBytes - 256, data.data(), 256) == 0);
}

TEST(cards_uf2_error_magics) {
  for (uint32_t offset : {0u, 4u, 508u}) {
    std::vector<uint8_t> file = goodFile();
    poke32(file, 2, offset, 0x12345678);
    expectError(file, Uf2Error::Magic, 2);
  }
}

TEST(cards_uf2_error_family) {
  std::vector<uint8_t> file = goodFile();
  poke32(file, 1, 28, 0xADA52840);
  expectError(file, Uf2Error::Family, 1);

  file = goodFile();
  poke32(file, 3, 8, 0);
  expectError(file, Uf2Error::Family, 3);
}

TEST(cards_uf2_error_payload) {
  std::vector<uint8_t> file = goodFile();
  poke32(file, 2, 16, 476);
  expectError(file, Uf2Error::Payload, 2);
  file = goodFile();
  poke32(file, 0, 16, 0);
  expectError(file, Uf2Error::Payload, 0);
}

TEST(cards_uf2_error_address) {
  std::vector<uint8_t> file = goodFile();
  poke32(file, 1, 12, kBase - 256);
  expectError(file, Uf2Error::Address, 1);

  // The last page would end past the card.
  file = goodFile();
  poke32(file, 3, 12, kFlashEnd);
  expectError(file, Uf2Error::Address, 3);

  file = goodFile();
  poke32(file, 3, 12, kBase + 0x380);
  expectError(file, Uf2Error::Address, 3);

  // A page in RAM, far from flash.
  file = goodFile();
  poke32(file, 3, 12, 0x20000000);
  expectError(file, Uf2Error::Address, 3);
}

TEST(cards_uf2_error_order) {
  std::vector<uint8_t> file = goodFile();
  poke32(file, 2, 12, kBase + 0x100);  // same as block 1
  expectError(file, Uf2Error::Order, 2);

  file = goodFile();
  poke32(file, 2, 12, kBase);  // below block 1
  expectError(file, Uf2Error::Order, 2);
}

TEST(cards_uf2_error_block_numbers) {
  std::vector<uint8_t> file = goodFile();
  poke32(file, 2, 20, 7);
  expectError(file, Uf2Error::BlockNumber, 2);

  file = goodFile();
  poke32(file, 1, 24, 5);
  expectError(file, Uf2Error::BlockNumber, 1);

  // A skipped block still counts in the numbering.
  const std::vector<uint8_t> page = pattern(256, 1);
  file = Uf2File().page(kBase, page.data()).skipped().bytes();
  poke32(file, 1, 20, 4);
  expectError(file, Uf2Error::BlockNumber, 1);
}

TEST(cards_uf2_error_precedence) {
  // Wrong in two ways: the earlier check in the order wins.
  std::vector<uint8_t> file = goodFile();
  poke32(file, 2, 16, 100);
  poke32(file, 2, 20, 9);
  expectError(file, Uf2Error::Payload, 2);

  file = goodFile();
  poke32(file, 2, 12, kBase);
  poke32(file, 2, 20, 9);
  expectError(file, Uf2Error::Order, 2);
}

TEST(cards_uf2_error_size) {
  Uf2Info info;
  CHECK(check(std::vector<uint8_t>(), info) == Uf2Error::Size);
  std::vector<uint8_t> file = goodFile();
  file.resize(700);
  CHECK(check(file, info) == Uf2Error::Size);
}

TEST(cards_uf2_error_no_data) {
  const std::vector<uint8_t> file = Uf2File().skipped().skipped().bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::NoData);
  CHECK_EQ(info.fileBlocks, 2);
  CHECK_EQ(info.dataBlocks, 0);
}

TEST(cards_uf2_error_read) {
  const std::vector<uint8_t> file = goodFile();
  FailingReader reader(file, 1024);
  Uf2Info info;
  CHECK(uf2Check(reader, info) == Uf2Error::Read);
  CHECK_EQ(info.errorBlock, 2);

  // And the sector walker gives -1 on the same file.
  FailingReader reader2(file, 1024);
  Uf2Sectors sectors(reader2);
  uint8_t out[kSectorBytes];
  uint32_t address = 0;
  CHECK_EQ(sectors.next(address, out), -1);
}

TEST(cards_uf2_sectors_rewind_repeats) {
  const std::vector<uint8_t> file = Uf2File()
                                        .image(kBase, pattern(600, 1))
                                        .image(kBase + 0x3000, pattern(300, 2))
                                        .bytes();
  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  Uf2Sectors sectors(reader);
  std::vector<uint8_t> first, second;
  for (int pass = 0; pass < 2; ++pass) {
    std::vector<uint8_t>& got = pass == 0 ? first : second;
    CHECK(sectors.rewind());
    uint8_t out[kSectorBytes];
    uint32_t address = 0;
    int n;
    while ((n = sectors.next(address, out)) == 1) {
      for (int i = 0; i < 4; ++i) got.push_back(static_cast<uint8_t>(address >> (8 * i)));
      got.insert(got.end(), out, out + kSectorBytes);
    }
    CHECK_EQ(n, 0);
  }
  CHECK_EQ(first.size(), 2 * (kSectorBytes + 4));
  CHECK(first == second);
}

TEST(cards_uf2_sectors_without_rewind) {
  const std::vector<uint8_t> data = pattern(256, 3);
  const std::vector<uint8_t> file = Uf2File().page(kBase + 0x2000, data.data()).bytes();
  MemoryReader reader(file.data(), static_cast<uint32_t>(file.size()));
  Uf2Sectors sectors(reader);
  uint8_t out[kSectorBytes];
  uint32_t address = 0;
  CHECK_EQ(sectors.next(address, out), 1);
  CHECK_EQ(address, kBase + 0x2000);
  CHECK(std::memcmp(out, data.data(), 256) == 0);
  CHECK_EQ(sectors.next(address, out), 0);
}

TEST(cards_uf2_error_text) {
  const Uf2Error all[] = {Uf2Error::None,    Uf2Error::Read,    Uf2Error::Size,
                          Uf2Error::Magic,   Uf2Error::Family,  Uf2Error::Payload,
                          Uf2Error::BlockNumber, Uf2Error::Address, Uf2Error::Order,
                          Uf2Error::NoData};
  for (Uf2Error e : all) {
    const char* text = uf2ErrorText(e);
    CHECK(text != nullptr);
    CHECK(std::strlen(text) > 0);
    CHECK(std::strlen(text) <= 24);
  }
}

TEST(cards_uf2_two_files_joined) {
  // The format lets UF2s be joined end to end, each numbered from 0.
  const std::vector<uint8_t> low = pattern(512, 30);
  const std::vector<uint8_t> high = pattern(768, 31);
  const std::vector<uint8_t> file =
      Uf2File().image(kBase, low).part().image(kBase + 8192, high).bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::None);
  CHECK_EQ(info.fileBlocks, 5);
  CHECK_EQ(info.dataBlocks, 5);
  CHECK_EQ(info.firstAddress, kBase);
  CHECK_EQ(info.endAddress, kBase + 8192 + 768);
  CHECK_EQ(info.sectors, 2);
}

TEST(cards_uf2_other_chips_part_is_skipped) {
  // A build for the RP2350 alongside ours, either side of it.
  constexpr uint32_t kRp2350 = 0xE48BFF59;
  const std::vector<uint8_t> ours = pattern(1024, 32);
  const std::vector<uint8_t> theirs = pattern(1024, 33);
  for (const bool oursFirst : {true, false}) {
    Uf2File file;
    if (oursFirst) {
      file.image(kBase, ours).part(kRp2350).image(kBase, theirs);
    } else {
      file.part(kRp2350).image(kBase, theirs).part().image(kBase, ours);
    }
    const std::vector<uint8_t> bytes = file.bytes();
    Uf2Info info;
    CHECK(check(bytes, info) == Uf2Error::None);
    CHECK_EQ(info.fileBlocks, 8);
    CHECK_EQ(info.dataBlocks, 4);
    CHECK_EQ(info.sectors, 1);

    MemoryReader reader(bytes.data(), static_cast<uint32_t>(bytes.size()));
    Uf2Sectors sectors(reader);
    uint32_t address = 0;
    std::vector<uint8_t> sector(kSectorBytes);
    CHECK_EQ(sectors.next(address, sector.data()), 1);
    CHECK_EQ(address, kBase);
    CHECK(std::memcmp(sector.data(), ours.data(), ours.size()) == 0);
    CHECK_EQ(sectors.next(address, sector.data()), 0);
  }
}

TEST(cards_uf2_only_another_chips_build) {
  const std::vector<uint8_t> file =
      Uf2File().part(0xE48BFF59).image(kBase, pattern(1024, 34)).bytes();
  Uf2Info info;
  CHECK(check(file, info) == Uf2Error::NoData);
}

TEST(cards_uf2_other_family_inside_our_part_is_damage) {
  // One block's family gone wrong must not be skipped, or the card gets a hole.
  std::vector<uint8_t> file = Uf2File().image(kBase, pattern(1024, 35)).bytes();
  poke32(file, 2, 28, 0xE48BFF59);
  expectError(file, Uf2Error::Family, 2);
  // And the other way round: ours turning up inside theirs.
  file = Uf2File().part(0xE48BFF59).image(kBase, pattern(1024, 36)).bytes();
  poke32(file, 3, 28, kUf2FamilyRp2040);
  expectError(file, Uf2Error::Family, 3);
}

TEST(cards_uf2_cut_off_partway) {
  // A download that stopped: whole blocks, but fewer than the file says.
  std::vector<uint8_t> file = Uf2File().image(kBase, pattern(2048, 37)).bytes();
  file.resize(5 * kUf2BlockBytes);
  expectError(file, Uf2Error::BlockNumber, 5);
  // The same in the second of two joined files.
  file = Uf2File().image(kBase, pattern(512, 38)).part().image(kBase + 4096, pattern(1024, 39))
             .bytes();
  file.resize(4 * kUf2BlockBytes);
  expectError(file, Uf2Error::BlockNumber, 4);
}

TEST(cards_uf2_part_that_restarts_early) {
  // Numbering that goes back to 0 before the count was reached.
  std::vector<uint8_t> file = Uf2File().image(kBase, pattern(1024, 40)).bytes();
  poke32(file, 2, 20, 0);
  expectError(file, Uf2Error::BlockNumber, 2);
  file = Uf2File().image(kBase, pattern(1024, 41)).bytes();
  poke32(file, 0, 24, 0);
  expectError(file, Uf2Error::BlockNumber, 0);
}
