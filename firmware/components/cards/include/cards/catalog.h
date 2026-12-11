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
//   wscards-index <tab> 3 <tab> <size of cards.json in bytes>
//   C <tab> id <tab> title <tab> status <tab> version <tab> flags <tab> creator <tab> license <tab> updated <tab> short description
//   D <tab> summary
//   P <tab> offset <tab> length
//   R <tab> README url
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
//   updated  when the card was last changed, YYYY-MM-DD; - when the catalogue doesn't say
//   P        where the card's panel is in panels.txt; only for a card whose panel says
//            something
//   R        the card's README.md on raw.githubusercontent.com; only for a card whose
//            panel says nothing, so the README is the next best thing
//   U size   16 when that firmware needs a 16MB card, else 2
//
// Every field is plain ASCII with no tabs or line breaks: other characters are folded to
// their nearest ASCII (curly quotes, dashes, accented letters) or '?', because that's all
// the screen's font has. A line break inside the summary is written as the two characters
// \n. Fields are cut to the lengths below.
//
// panels.txt, written beside the index in the same pass, holds what each card's info.yaml
// says about the Computer's panel: its knobs, switch, jacks and LEDs. One block a card,
// read whole when its panel is looked at (panel.h):
//
//   K <tab> view <tab> section <tab> key <tab> type <tab> label <tab> description
//   S <tab> switch position <tab> what it does
//   V <tab> view <tab> id <tab> name
//   W <tab> id of the view to show first
//   N <tab> card id
//
// K is one knob, jack or LED. section is c (a knob or the switch), i (a jack in), o (a jack
// out) or l (an LED); key is the site's name for it (main, x, cv_1, audio_out_l, LED0...).
// view is - for what the panel always shows, or the number of a V line: a panel per
// switch position, or one of a card's own panel layouts. A view's K lines are only the
// ones that differ from the - ones. N ends the block, so a block can be checked against
// the card it was looked up for.
// Where the site publishes them.
constexpr const char* kCatalogUrl = "https://computer.musicthing.co.uk/cards.json";
constexpr const char* kFingerprintsUrl =
    "https://computer.musicthing.co.uk/firmware-fingerprints.json";
// The ETag the catalogue came with, kept beside it, so the site can be asked whether it
// has anything newer without sending three megabytes to find out.
constexpr const char* kCatalogEtagFile = "wscards/cards.etag";
constexpr const char* kFingerprintsFile = "wscards/fingerprints.json";

constexpr int kIndexVersion = 3;
constexpr const char* kIndexMagic = "wscards-index";
constexpr const char* kCatalogFile = "wscards/cards.json";
constexpr const char* kIndexFile = "wscards/index.txt";
constexpr const char* kPanelsFile = "wscards/panels.txt";
// A card's README, for a card whose panel says nothing: readme/<id>.md, as fetched.
constexpr const char* kReadmeFolder = "wscards/readme";
// Bigger than any README is likely to be, and as much as the page will read.
constexpr uint32_t kMaxReadmeBytes = 65536;
// The user's own notes on a card: notes/<id>.txt, plain text, written on the board or on a
// computer. Nothing else writes in this folder.
constexpr const char* kNotesFolder = "wscards/notes";
// As much of a note as the board shows and edits.
constexpr int kMaxNoteBytes = 4096;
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
constexpr int kPanelKeyLength = 15;
constexpr int kPanelLabelLength = 60;
constexpr int kPanelTextLength = 1200;
constexpr int kPanelViewLength = 24;

struct CatalogBuild {
  bool ok = false;
  int cards = 0;
  int firmwares = 0;
  // Firmwares left out because they have no sha256 or URL, or a card had more than
  // kMaxFirmwares.
  int skipped = 0;
  // Cards with a panel in panels.txt, and cards with a README instead.
  int panels = 0;
  int readmes = 0;
};

// Called now and then with how much of cards.json has been read.
using CatalogProgress = void (*)(uint32_t done, uint32_t total, void* context);

// Reads cards.json and writes the index beside it: to "<indexPath>.new" first, renamed
// over the old one only when it's whole. Not ok when either file can't be used or the
// JSON isn't what's expected; the old index is left alone then. With `panelsPath`, the
// cards' panels go there the same way, renamed into place just before the index; without
// it there are no P lines.
CatalogBuild buildCatalogIndex(const char* jsonPath, const char* indexPath,
                               CatalogProgress progress = nullptr, void* context = nullptr,
                               const char* panelsPath = nullptr);

// The address of a card's README.md as raw text, from the github.com page the catalogue
// gives: github.com/<owner>/<repo>/blob/<ref>/<path> becomes
// raw.githubusercontent.com/<owner>/<repo>/<ref>/<path>. One already on
// raw.githubusercontent.com is kept. False for anything else, or one that won't fit in
// kFirmwareUrlLength or has characters other than printable ASCII.
bool readmeRawUrl(const char* pageUrl, char* out, int size);

// "<root>/wscards/readme/<id>.md", where a card's README is kept. The id's characters other
// than letters, digits, '-' and '_' become '_'. False when the id is empty or it doesn't fit.
bool readmePath(const char* root, const char* cardId, char* out, int size);

// "<root>/wscards/notes/<id>.txt", where the user's note on a card is kept. The id's
// characters change as for readmePath(). False when the id is empty or it doesn't fit.
bool notePath(const char* root, const char* cardId, char* out, int size);

// Folds `length` bytes of UTF-8 text a person wrote to the printable ASCII the screen can
// draw, keeping its spaces and line breaks as they are: accented letters and curly quotes
// become their nearest ASCII, \r goes, a tab becomes a space, other control characters go,
// and anything else becomes '?'. A byte order mark at the start goes too. Returns the
// length written to `out`, which is always terminated; `cut` says the text didn't all fit.
int foldPlainText(const char* utf8, int length, char* out, int size, bool& cut);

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

// Everything the index holds about one card. About 3KB, so keep one, not a stack of them.
struct CardDetail {
  char id[kCardIdLength + 1] = "";
  char title[kCardTitleLength + 1] = "";
  char version[kCardVersionLength + 1] = "";
  char creator[kCardCreatorLength + 1] = "";
  char license[kCardLicenseLength + 1] = "";
  char updated[11] = "";  // YYYY-MM-DD, or "" when the catalogue doesn't say
  char shortDescription[kCardShortLength + 1] = "";
  // Line breaks are real '\n' characters here.
  char summary[kCardSummaryLength + 1] = "";
  char status = '-';
  bool draft = false;
  bool needs16mb = false;
  int firmwareCount = 0;
  CardFirmware firmwares[kMaxFirmwares];
  // Where its panel is in panels.txt; a length of 0 when it has none.
  uint32_t panelOffset = 0;
  uint32_t panelLength = 0;
  // Its README, for a card with no panel; "" otherwise.
  char readmeUrl[kFirmwareUrlLength + 1] = "";
  bool hasPanel() const { return panelLength > 0; }
  bool hasReadme() const { return readmeUrl[0] != '\0'; }
};

// What the list of cards needs, held in memory for every card: about 40 bytes each.
struct CardEntry {
  static constexpr int kTitleLength = 27;
  uint32_t offset = 0;  // of its C line in the index
  char title[kTitleLength + 1] = "";
  char status = '-';
  bool draft = false;
  bool needs16mb = false;
  uint8_t firmwares = 0;
  uint32_t updated = 0;  // YYYYMMDD, so later is bigger; 0 when the catalogue doesn't say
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
