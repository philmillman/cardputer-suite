#include "clack/songs.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

namespace clack {
namespace {

// Ahead of the song in every file: this, the place it belongs to, and its name.
constexpr uint8_t kMagic[4] = {'C', 'L', 'S', '1'};
constexpr int kHeader = 4 + 1 + Songs::kNameLength;
constexpr const char* kWorking = "clack-working.clk";
constexpr uint32_t kQuietMs = 3000;

uint32_t strikes(const Looper& looper) {
  uint32_t n = 0;
  for (int l = 0; l < kLoops; ++l) n += looper.strikes(l);
  return n;
}

}  // namespace

void Songs::fileFor(int slot, char* out, int size) {
  std::snprintf(out, static_cast<size_t>(size), "clack-%02d.clk", slot + 1);
}

void Songs::settle() {
  edits_ = keptEdits_ = looper_.edits();
  version_ = keptVersion_ = params_.version();
}

bool Songs::changed() const {
  return edits_ != looper_.edits() || version_ != params_.version();
}

bool Songs::write(const char* file, int slot, const char* name) {
  board_.pause();
  looper_.halt();
  const int size = kHeader + looper_.encode(nullptr);
  std::unique_ptr<uint8_t[]> data(new (std::nothrow) uint8_t[static_cast<size_t>(size)]);
  bool ok = false;
  if (!data) {
    error_ = "Not enough memory";
  } else {
    std::memcpy(data.get(), kMagic, 4);
    data[4] = static_cast<uint8_t>(slot);
    std::memset(&data[5], 0, kNameLength);
    std::memcpy(&data[5], name, std::strlen(name) > kNameLength ? kNameLength : std::strlen(name));
    looper_.encode(&data[kHeader]);
    ok = board_.writeFile(file, data.get(), size);
    if (!ok) error_ = "Couldn't save it";
  }
  board_.resume();
  return ok;
}

bool Songs::read(const char* file, int& slot, char* name) {
  const int size = board_.readFile(file, nullptr, 0);
  if (size <= kHeader) {
    error_ = "Can't be read";
    return false;
  }
  std::unique_ptr<uint8_t[]> data(new (std::nothrow) uint8_t[static_cast<size_t>(size)]);
  if (!data) {
    error_ = "Not enough memory";
    return false;
  }
  if (board_.readFile(file, data.get(), size) != size || std::memcmp(data.get(), kMagic, 4) != 0) {
    error_ = "Can't be read";
    return false;
  }
  board_.pause();
  const bool ok = looper_.decode(&data[kHeader], size - kHeader);
  board_.resume();
  if (!ok) {
    error_ = "Can't be read";
    return false;
  }
  slot = data[4] < kSlots ? data[4] : -1;
  std::memcpy(name, &data[5], kNameLength);
  name[kNameLength] = '\0';
  return true;
}

void Songs::begin() {
  // The names, a file at a time.
  for (int i = 0; i < kSlots; ++i) {
    names_[i][0] = '\0';
    char file[24];
    fileFor(i, file, sizeof(file));
    const int size = board_.readFile(file, nullptr, 0);
    if (size <= kHeader) continue;
    std::unique_ptr<uint8_t[]> data(new (std::nothrow) uint8_t[static_cast<size_t>(size)]);
    if (!data || board_.readFile(file, data.get(), size) != size) continue;
    if (std::memcmp(data.get(), kMagic, 4) != 0) continue;
    std::memcpy(names_[i], &data[5], kNameLength);
    names_[i][kNameLength] = '\0';
    if (!names_[i][0]) std::snprintf(names_[i], sizeof(names_[i]), "song %d", i + 1);
  }
  int slot = -1;
  char name[kNameLength + 1];
  if (read(kWorking, slot, name) && slot >= 0 && used(slot)) current_ = slot;
  settle();
}

bool Songs::save(int slot, const char* name) {
  if (slot < 0 || slot >= kSlots) return false;
  char file[24];
  fileFor(slot, file, sizeof(file));
  if (!write(file, slot, name)) return false;
  std::snprintf(names_[slot], sizeof(names_[slot]), "%s", name);
  current_ = slot;
  // The working copy still says where the song used to be.
  write(kWorking, slot, name);
  settle();
  return true;
}

bool Songs::open(int slot) {
  if (slot < 0 || slot >= kSlots || !used(slot)) return false;
  char file[24];
  fileFor(slot, file, sizeof(file));
  int from = -1;
  char name[kNameLength + 1];
  if (!read(file, from, name)) return false;
  current_ = slot;
  settle();
  keptEdits_ = edits_ - 1;  // the working copy is another song
  return true;
}

bool Songs::erase(int slot) {
  if (slot < 0 || slot >= kSlots || !used(slot)) return false;
  char file[24];
  fileFor(slot, file, sizeof(file));
  board_.pause();
  const bool ok = board_.removeFile(file);
  board_.resume();
  if (!ok) {
    error_ = "Couldn't delete it";
    return false;
  }
  names_[slot][0] = '\0';
  if (current_ == slot) current_ = -1;
  return true;
}

void Songs::newSong() {
  board_.pause();
  looper_.newSong();
  board_.resume();
  current_ = -1;
  settle();
  keptEdits_ = edits_ - 1;
}

void Songs::tick(uint32_t nowMs) {
  const uint32_t edits = looper_.edits();
  const uint32_t version = params_.version();
  const uint32_t played = strikes(looper_);
  // Saving would disarm a loop that's waiting for its first hit.
  bool armed = false;
  for (int l = 0; l < kLoops; ++l) armed = armed || looper_.state(l) == LoopState::Armed;
  if (armed || looper_.playing() || edits != seenEdits_ || version != seenVersion_ || played != seenStrikes_) {
    seenEdits_ = edits;
    seenVersion_ = version;
    seenStrikes_ = played;
    quietSince_ = nowMs;
    return;
  }
  if (nowMs - quietSince_ < kQuietMs) return;
  if (edits == keptEdits_ && version == keptVersion_) return;
  // Whether or not it worked: trying again every moment would only stop the sound more.
  keptEdits_ = edits;
  keptVersion_ = version;
  write(kWorking, current_ < 0 ? 255 : current_, current_ < 0 ? "" : names_[current_]);
}

}  // namespace clack
