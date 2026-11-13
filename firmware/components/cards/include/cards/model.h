#pragma once
#include <cstdint>

#include "cards/card_writer.h"

namespace cards {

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

  // False when a job is already running or the source doesn't exist.
  virtual bool startWrite(const WriteSource& source) = 0;
  virtual JobStatus job() const = 0;

  // Tells a Computer in its boot ROM to start its card. False when there isn't one, or a
  // job is running.
  virtual bool restartComputer() = 0;
};

}  // namespace cards
