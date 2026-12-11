#pragma once
#include <cstdint>

#include "cards/card_writer.h"
#include "cards/catalog.h"

namespace cards {

class CardPanel;

// Where everything lives on the SD card, under its mount point.
constexpr const char* kCardsFolder = "wscards";
constexpr const char* kLocalFolder = "wscards/local";

// What's on the other end of the USB cable.
enum class Link : uint8_t {
  None,     // nothing plugged in
  Other,    // something, but not a Computer in its boot ROM
  BootRom,  // a Computer waiting to be written
};

struct LinkStatus {
  Link link = Link::None;
  uint16_t vid = 0;
  uint16_t pid = 0;
};

// A firmware to write: one of the user's own files, or a card from the catalogue.
struct WriteSource {
  enum class Kind : uint8_t { LocalFile, CatalogCard };
  Kind kind = Kind::LocalFile;
  int index = 0;    // which file, or which card
  int variant = 0;  // which of a card's firmwares
};

// One of the user's own UF2s, from kLocalFolder.
struct LocalFile {
  static constexpr int kNameLength = 47;
  char name[kNameLength + 1] = "";  // with its ".uf2"
  uint32_t bytes = 0;
};

enum class JobKind : uint8_t { None, Write };

// The catalogue of cards on the SD card.
enum class CatalogState : uint8_t {
  Missing,   // no cards.json there
  Building,  // reading cards.json into the index; `done` of `total` says how far
  Ready,
  Broken,    // cards.json or the index couldn't be read
};

struct CatalogStatus {
  CatalogState state = CatalogState::Missing;
  uint32_t done = 0;
  uint32_t total = 0;
  int cards = 0;  // when Ready
};

// What's on the card in the Computer's slot, as far as has been found out.
enum class SlotState : uint8_t {
  Unknown,   // not looked at yet
  Reading,
  Known,     // a card the site lists; see title and firmware
  Unlisted,  // something is on it, and it isn't one the site lists
  Blank,     // every byte the same: a blank card, or no card at all
  NoList,    // there's no list of cards on the SD card to look it up in
  Failed,    // the Computer stopped answering
};

struct SlotInfo {
  SlotState state = SlotState::Unknown;
  char title[kCardTitleLength + 1] = "";
  char firmware[kFirmwareNameLength + 1] = "";
  int cards = 0;  // how many cards share this firmware, when more than one
};

// The job the worker is on, or the last one it finished.
struct JobStatus {
  JobKind kind = JobKind::None;
  bool running = false;
  char name[40] = "";  // what it's writing, for the screen
  WritePhase phase = WritePhase::Idle;
  uint32_t done = 0;
  uint32_t total = 0;
  WriteResult result;  // once it isn't running
};

// What the screens can ask of the board. The firmware does the work on its own task, so
// nothing here blocks; the screens start a job and then watch job(). The desktop renderer
// and tests use a fake.
class Model {
 public:
  virtual ~Model() = default;

  virtual LinkStatus link() const = 0;
  virtual bool sdCard() const = 0;

  // The user's own files, in name order.
  virtual int localCount() const = 0;
  virtual bool localFile(int index, LocalFile& out) const = 0;
  // Looks at the folder again.
  virtual void scanLocal() = 0;

  // The catalogue. Cards are in the site's order, which is by their number; the Cards page
  // sorts its own list.
  virtual CatalogStatus catalog() const = 0;
  // What the list shows for a card. False when there's no such card, or the catalogue
  // isn't Ready.
  virtual bool card(int index, CardEntry& out) const = 0;
  // Which of the card's firmwares are on the SD card: bit 0 for its first, and so on.
  virtual uint8_t cardOnSd(int index) const = 0;
  // Everything about a card, read from the SD card. Quick, but not free: call it when a
  // card is opened, not on every frame.
  virtual bool cardDetail(int index, CardDetail& out) = 0;
  // The size of a firmware's file on the SD card, or 0 when it isn't there. Reads the
  // card too.
  virtual uint32_t firmwareBytes(const char* sha256) const = 0;
  // A card's panel, from panels.txt. False when it has none, the catalogue isn't Ready, or
  // it can't be read. Reads the SD card, and holds the block in `out` (up to 16KB).
  virtual bool cardPanel(const CardDetail& card, CardPanel& out) = 0;
  // A card's README from the SD card, as text for the screen (readme_text.h), into `out`.
  // False when it isn't on the SD card, or can't be read.
  virtual bool readmeText(const CardDetail& card, char* out, int size) = 0;

  // The stars the user has given a card, 0 to kMaxStars (scores.h); 0 when none.
  virtual uint8_t cardScore(int index) const = 0;
  // Gives card `index`, which is `card`, its stars, 0 taking them away, and writes them to
  // the SD card at once. False when the catalogue isn't Ready or the SD card can't be
  // written; the score stays as it was then.
  virtual bool setCardScore(int index, const CardDetail& card, uint8_t stars) = 0;
  // Goes up each time a score changes, so a list sorted or filtered by them knows to look
  // again.
  virtual uint32_t scoreChanges() const = 0;

  // The user's note on a card (notes/<id>.txt), folded to what the screen can draw
  // (foldPlainText), into `out`. Returns its length, 0 when it has none, or -1 when it can't
  // be read. `cut` says there was more than fits in `out`.
  virtual int noteText(const CardDetail& card, char* out, int size, bool& cut) = 0;
  // Writes a card's note in place of what was there; an empty one deletes it. False when
  // the SD card can't be written.
  virtual bool saveNote(const CardDetail& card, const char* text) = 0;
  // The size of a card's note on the SD card, 0 when it has none.
  virtual uint32_t noteBytes(const CardDetail& card) const = 0;

  // False when a job is already running or the source doesn't exist. A catalogue card's
  // firmware has to be on the SD card.
  virtual bool startWrite(const WriteSource& source) = 0;
  virtual JobStatus job() const = 0;

  // Tells a Computer in its boot ROM to start its card. False when there isn't one, or a
  // job is running.
  virtual bool restartComputer() = 0;

  // Reads the start of the card in the slot and looks it up, without changing it. False
  // when there's no Computer in its boot ROM, or a job is running. slot() says how it
  // went, and goes back to Unknown when the Computer leaves.
  virtual bool startIdentify() = 0;
  virtual SlotInfo slot() const = 0;
};

}  // namespace cards
