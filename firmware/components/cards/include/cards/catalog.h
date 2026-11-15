#pragma once
#include <cstdint>
#include <cstdio>
#include <memory>

namespace cards {

// The Workshop Computer site publishes every program card in one file, cards.json: about
// 3MB, most of it panel drawings this has no use for. It's kept on the SD card as it was
// downloaded, and boiled down once into index.txt, which is small enough to walk quickly
// and simple enough to read a line at a time:
//
//   wscards-index <tab> 1 <tab> <size of cards.json in bytes>
//   C <tab> id <tab> title <tab> status <tab> version <tab> flags <tab> creator <tab> license <tab> short description
//   D <tab> summary
//   U <tab> 2 or 16 <tab> sha256 <tab> name <tab> url
//   ...
//   E <tab> <number of cards>
//
// One C line starts each card, in the site's order. Its D line and U lines follow; a card
// has one U line for each firmware, and may have none. The E line is last, so an index
// that was cut off while being written is known by its absence.
//
//   status   R released, B beta, W work in progress, - not said
//   flags    any of: d draft, x every firmware needs a 16MB card; - for none
//   U size   16 when that firmware needs a 16MB card, else 2
//
// Every field is plain ASCII with no tabs or line breaks: other characters are folded to
// their nearest ASCII (curly quotes, dashes, accented letters) or '?', because that's all
// the screen's font has. A line break inside the summary is written as the two characters
// \n. Fields are cut to the lengths below.
// Where the site publishes them.
constexpr const char* kCatalogUrl = "https://computer.musicthing.co.uk/cards.json";
constexpr const char* kFingerprintsUrl =
    "https://computer.musicthing.co.uk/firmware-fingerprints.json";
// The ETag the catalogue came with, kept beside it, so the site can be asked whether it
// has anything newer without sending three megabytes to find out.
constexpr const char* kCatalogEtagFile = "wscards/cards.etag";
constexpr const char* kFingerprintsFile = "wscards/fingerprints.json";

constexpr int kIndexVersion = 1;
constexpr const char* kIndexMagic = "wscards-index";
constexpr const char* kCatalogFile = "wscards/cards.json";
constexpr const char* kIndexFile = "wscards/index.txt";
// A firmware is kept under the hash the catalogue gives for it, so two files can never be
// mistaken for each other and a changed one never overwrites the old: <hash>.uf2 here.
constexpr const char* kFirmwareFolder = "wscards/uf2";

constexpr int kCardIdLength = 31;
constexpr int kCardTitleLength = 40;
constexpr int kCardVersionLength = 16;
constexpr int kCardCreatorLength = 48;
constexpr int kCardLicenseLength = 24;
constexpr int kCardShortLength = 160;
constexpr int kCardSummaryLength = 1000;
constexpr int kFirmwareNameLength = 48;
constexpr int kFirmwareUrlLength = 255;
constexpr int kMaxFirmwares = 4;

struct CatalogBuild {
  bool ok = false;
  int cards = 0;
  int firmwares = 0;
  // Firmwares left out because they have no sha256 or URL, or a card had more than
  // kMaxFirmwares.
  int skipped = 0;
};

// Called now and then with how much of cards.json has been read.
using CatalogProgress = void (*)(uint32_t done, uint32_t total, void* context);

// Reads cards.json and writes the index beside it: to "<indexPath>.new" first, renamed
// over the old one only when it's whole. Not ok when either file can't be used or the
// JSON isn't what's expected; the old index is left alone then.
CatalogBuild buildCatalogIndex(const char* jsonPath, const char* indexPath,
                               CatalogProgress progress = nullptr, void* context = nullptr);

// Folds UTF-8 to the printable ASCII the screen can draw, into `out` (terminated, at most
// `size` - 1 characters). Tabs, line breaks and other control characters become spaces,
// runs of spaces become one, and the ends are trimmed. With `keepLines`, a line break
// becomes the two characters \n instead of a space.
void foldToAscii(const char* utf8, char* out, int size, bool keepLines = false);

struct CardFirmware {
  char name[kFirmwareNameLength + 1] = "";
  char sha256[65] = "";
  char url[kFirmwareUrlLength + 1] = "";
  bool needs16mb = false;
};

// Everything the index holds about one card. About 2.5KB, so keep one, not a stack of them.
struct CardDetail {
  char id[kCardIdLength + 1] = "";
  char title[kCardTitleLength + 1] = "";
  char version[kCardVersionLength + 1] = "";
  char creator[kCardCreatorLength + 1] = "";
  char license[kCardLicenseLength + 1] = "";
  char shortDescription[kCardShortLength + 1] = "";
  // Line breaks are real '\n' characters here.
  char summary[kCardSummaryLength + 1] = "";
  char status = '-';
  bool draft = false;
  bool needs16mb = false;
  int firmwareCount = 0;
  CardFirmware firmwares[kMaxFirmwares];
};

// What the list of cards needs, held in memory for every card: about 36 bytes each.
struct CardEntry {
  static constexpr int kTitleLength = 27;
  uint32_t offset = 0;  // of its C line in the index
  char title[kTitleLength + 1] = "";
  char status = '-';
  bool draft = false;
  bool needs16mb = false;
  uint8_t firmwares = 0;
};

// The index, opened: the list of cards in memory, and the rest read from the file when a
// card is looked at.
class CatalogIndex {
 public:
  static constexpr int kMaxCards = 400;

  CatalogIndex() = default;
  ~CatalogIndex() { close(); }
  CatalogIndex(const CatalogIndex&) = delete;
  CatalogIndex& operator=(const CatalogIndex&) = delete;

  // Reads the index through once. False when it's missing, from another version, cut off,
  // or malformed; then count() is 0.
  bool open(const char* indexPath);
  void close();
  bool isOpen() const { return file_ != nullptr; }

  int count() const { return count_; }
  // The size of the cards.json this index was built from, to tell a stale index.
  uint32_t catalogBytes() const { return catalogBytes_; }
  const CardEntry* entry(int index) const;
  // Reads one card's lines from the file.
  bool read(int index, CardDetail& out);

 private:
  std::FILE* file_ = nullptr;
  std::unique_ptr<CardEntry[]> entries_;
  int count_ = 0;
  uint32_t catalogBytes_ = 0;
};

// True when `indexPath` holds a whole index of this version built from a cards.json of
// `catalogBytes` bytes. Cheap: it reads the first line and the last.
bool catalogIndexIsCurrent(const char* indexPath, uint32_t catalogBytes);

// "<root>/wscards/uf2/<sha256>.uf2", where a firmware is kept. False when it doesn't fit.
bool firmwarePath(const char* root, const char* sha256, char* out, int size);

}  // namespace cards
