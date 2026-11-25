#include "sistra/samples_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "ui/app.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace sistra {
namespace {

constexpr int kRowHeight = 11;

bool lessThan(const FileInfo& a, const FileInfo& b) {
  if (a.folder != b.folder) return a.folder;
  // Case-insensitive, so "Kick" sorts with "kick".
  for (int i = 0;; ++i) {
    const char ca = static_cast<char>(a.name[i] >= 'A' && a.name[i] <= 'Z' ? a.name[i] + 32 : a.name[i]);
    const char cb = static_cast<char>(b.name[i] >= 'A' && b.name[i] <= 'Z' ? b.name[i] + 32 : b.name[i]);
    if (ca != cb) return ca < cb;
    if (ca == '\0') return false;
  }
}

void joinPath(const char* folder, const char* name, char* out, int size) {
  if (folder[0]) {
    std::snprintf(out, static_cast<size_t>(size), "%s/%s", folder, name);
  } else {
    std::snprintf(out, static_cast<size_t>(size), "%s", name);
  }
}

void formatSeconds(uint32_t frames, uint16_t rate, char* out, int size) {
  const uint32_t ms = rate ? static_cast<uint32_t>(static_cast<uint64_t>(frames) * 1000u / rate) : 0;
  if (ms < 1000) {
    std::snprintf(out, static_cast<size_t>(size), "%lums", static_cast<unsigned long>(ms));
    return;
  }
  const uint32_t tenths = ms / 100;
  if (tenths < 600) {
    std::snprintf(out, static_cast<size_t>(size), "%lu.%lus", static_cast<unsigned long>(tenths / 10),
                  static_cast<unsigned long>(tenths % 10));
  } else {
    std::snprintf(out, static_cast<size_t>(size), "%lum%02lus",
                  static_cast<unsigned long>(tenths / 600),
                  static_cast<unsigned long>((tenths / 10) % 60));
  }
}

void formatSize(uint32_t bytes, char* out, int size) {
  if (bytes < 1024 * 1024) {
    std::snprintf(out, static_cast<size_t>(size), "%luK", static_cast<unsigned long>((bytes + 1023) / 1024));
  } else {
    std::snprintf(out, static_cast<size_t>(size), "%lu.%luM", static_cast<unsigned long>(bytes >> 20),
                  static_cast<unsigned long>(((bytes >> 10) & 1023) * 10 / 1024));
  }
}

}  // namespace

SampleRef sampleRef(const Pool& pool, int index) {
  SampleRef r;
  if (index < 0 || index >= pool.count()) return r;
  const PoolEntry& e = pool.entry(index);
  if (poolAdpcm(e.rate)) {
    r.blocks = pool.bytes(e);
  } else {
    r.data = pool.frames(e);
  }
  r.frames = e.frames;
  r.rate = poolHz(e.rate);
  return r;
}

void displayName(const char* file, char* out, int size) {
  std::snprintf(out, static_cast<size_t>(size), "%s", file);
  const int n = static_cast<int>(std::strlen(out));
  if (n > 4 && isWavName(out)) out[n - 4] = '\0';
}

bool isWavName(const char* name) {
  const size_t n = std::strlen(name);
  if (n < 5) return false;
  const char* ext = name + n - 4;
  return ext[0] == '.' && (ext[1] == 'w' || ext[1] == 'W') && (ext[2] == 'a' || ext[2] == 'A') &&
         (ext[3] == 'v' || ext[3] == 'V');
}

void SamplesScreen::refresh() { open(folder_); }

void SamplesScreen::open(const char* folder) {
  std::snprintf(folder_, sizeof(folder_), "%s", folder);
  listed_ = true;
  selected_ = 0;
  scroll_ = 0;
  playing_ = -1;
  if (!backend_.sdReady()) {
    count_ = -1;
    return;
  }
  const int n = backend_.listFolder(folder_, files_, kMaxFiles);
  count_ = 0;
  if (n < 0) {
    count_ = -1;
    return;
  }
  // Only folders and WAVs, and nothing hidden. In place: the list is too big for the
  // UI task's stack twice over.
  for (int i = 0; i < n; ++i) {
    if (files_[i].name[0] == '.') continue;
    if (!files_[i].folder && !isWavName(files_[i].name)) continue;
    if (count_ != i) files_[count_] = files_[i];
    ++count_;
  }
  std::sort(files_, files_ + count_, lessThan);
}

void SamplesScreen::selectedPath(char* out, int size) const {
  joinPath(folder_, files_[selected_].name, out, size);
}

int SamplesScreen::poolIndexOf(int file) const {
  if (file < 0 || file >= count_ || files_[file].folder) return -1;
  char path[kPathLength];
  joinPath(folder_, files_[file].name, path, sizeof(path));
  return backend_.pool().find(hashText(path), files_[file].size, files_[file].time, rate_);
}

void SamplesScreen::choose(ui::App& app, bool assign) {
  if (count_ <= 0) return;
  const FileInfo& f = files_[selected_];
  if (f.folder) {
    char path[kPathLength];
    joinPath(folder_, f.name, path, sizeof(path));
    if (std::strlen(path) >= kPathLength - 1) {
      app.toast("Folder path too long");
      return;
    }
    open(path);
    return;
  }
  char path[kPathLength];
  selectedPath(path, sizeof(path));
  if (std::strlen(path) >= kPathLength - 1) {
    app.toast("Name too long for a project");
    return;
  }
  const int index = poolIndexOf(selected_);
  if (index >= 0) {
    if (assign && target_) {
      target_->assignSample(path, rate_, app);
    } else {
      backend_.preview(sampleRef(backend_.pool(), index));
      playing_ = selected_;
    }
    return;
  }
  if (backend_.job().state == JobState::Running) {
    app.toast("Still loading");
    return;
  }
  // The samples the project uses stay in the pool.
  uint32_t keep[kProjectSamples];
  int kept = 0;
  const Project& project = backend_.project();
  for (const SampleSlot& slot : project.samples) {
    if (slot.used()) keep[kept++] = hashText(slot.path);
  }
  if (!backend_.startImport(path, f.size, f.time, rate_, keep, kept)) {
    app.toast("Can't load now");
    return;
  }
  waiting_ = true;
  assignAfter_ = assign && target_;
  std::snprintf(pending_, sizeof(pending_), "%s", path);
  backend_.stopPreview();
  playing_ = -1;
}

bool SamplesScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  if (!listed_) open(folder_);
  switch (key.action) {
    case ui::Action::Up:
    case ui::Action::Down: {
      if (count_ <= 0) return true;
      const int d = key.action == ui::Action::Up ? -1 : 1;
      selected_ = std::max(0, std::min(count_ - 1, selected_ + d * (key.big ? 8 : 1)));
      return true;
    }
    case ui::Action::Enter:
      choose(app, key.shift);
      return true;
    case ui::Action::Back: {
      if (folder_[0] == '\0') return false;
      // Up a folder, with the one we came from selected.
      char from[kPathLength];
      std::snprintf(from, sizeof(from), "%s", folder_);
      char* slash = std::strrchr(folder_, '/');
      char parent[kPathLength] = "";
      if (slash) {
        *slash = '\0';
        std::snprintf(parent, sizeof(parent), "%s", folder_);
      }
      open(parent);
      const char* leaf = std::strrchr(from, '/');
      leaf = leaf ? leaf + 1 : from;
      for (int i = 0; i < count_; ++i) {
        if (files_[i].folder && std::strcmp(files_[i].name, leaf) == 0) selected_ = i;
      }
      return true;
    }
    case ui::Action::Char:
      if (!key.pressed) return false;
      if (key.ch == 'q') {
        // 32kHz, then 24kHz, then 16kHz, then 32kHz ADPCM, and round again.
        constexpr uint16_t kAdpcm = 32000 | kAdpcmBit;
        rate_ = rate_ == 32000   ? 24000
                : rate_ == 24000 ? 16000
                : rate_ == 16000 ? kAdpcm
                                 : 32000;
        app.toast(rate_ == 32000   ? "New loads: 32kHz, best sound"
                  : rate_ == 24000 ? "New loads: 24kHz, 1/3 longer"
                  : rate_ == 16000 ? "New loads: 16kHz, twice as long"
                                   : "New loads: ADPCM, 4x long, some hiss");
        return true;
      }
      if (key.ch == ' ') {
        backend_.stopPreview();
        playing_ = -1;
        return true;
      }
      if (key.ch == 'r') {
        open(folder_);
        return true;
      }
      return false;
    default:
      return false;
  }
}

void SamplesScreen::tick(uint32_t, ui::App& app) {
  if (!listed_) open(folder_);
  if (!waiting_) return;
  const JobStatus job = backend_.job();
  if (job.state != JobState::Done) return;
  waiting_ = false;
  backend_.clearJob();
  if (job.result != ImportResult::Ok && job.result != ImportResult::AlreadyThere) {
    char text[40];
    std::snprintf(text, sizeof(text), "Can't load: %s", importResultText(job.result));
    app.toast(text, 2500);
    return;
  }
  if (assignAfter_ && target_) {
    target_->assignSample(pending_, rate_, app);
  } else {
    backend_.preview(sampleRef(backend_.pool(), job.poolIndex));
    for (int i = 0; i < count_; ++i) {
      char path[kPathLength];
      joinPath(folder_, files_[i].name, path, sizeof(path));
      if (std::strcmp(path, pending_) == 0) playing_ = i;
    }
  }
}

void SamplesScreen::onHide(ui::App&) {
  backend_.stopPreview();
  playing_ = -1;
}

void SamplesScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App&) {
  if (!listed_) open(folder_);
  const int x = body.x + ui::kMargin;
  const int w = body.w - 2 * ui::kMargin;

  // Where we are, and what new loads keep.
  char where[kPathLength + 12];
  std::snprintf(where, sizeof(where), "%s%s%s", kSamplesFolder + 1, folder_[0] ? "/" : "",
                folder_);
  const char* rateText = poolAdpcm(rate_)  ? "ADP"
                         : rate_ == 32000 ? "32k"
                         : rate_ == 24000 ? "24k"
                                          : "16k";
  const int pillW = ui::Canvas::textWidth(rateText, ui::Font::Small) + 6;
  canvas.fillRect(x + w - pillW, body.y + 1, pillW, 9, rate_ == kSampleRate ? ui::kPanelHi : ui::kInfoDim);
  canvas.text({x + w - pillW, body.y + 1, pillW, 9}, rateText,
              rate_ == kSampleRate ? ui::kText : ui::kInfo, ui::Font::Small, ui::Align::Center);
  canvas.text(x, body.y + 2, where, ui::kTextDim, ui::Font::Small, w - pillW - 4);

  // The pool, or the load going on, along the bottom.
  const int footY = body.bottom() - 11;
  const JobStatus job = backend_.job();
  const Pool& pool = backend_.pool();
  char foot[48];
  float fraction = 0.0f;
  uint8_t fill = ui::kAccentDim;
  if (job.state == JobState::Running) {
    std::snprintf(foot, sizeof(foot), "Loading %s", job.label);
    fraction = job.progress;
    fill = ui::kInfoDim;
  } else if (!pool.mounted()) {
    std::snprintf(foot, sizeof(foot), "No sample pool in flash");
  } else {
    // The room left, in seconds kept the way new loads will be, as the pill says.
    const uint32_t capacity = pool.capacityBytes();
    const uint32_t used = pool.usedBytes();
    const uint32_t left = (capacity > used ? capacity - used : 0) / Pool::bytesPerSecond(rate_);
    std::snprintf(foot, sizeof(foot), "Pool %d samples, %lus left", pool.count(),
                  static_cast<unsigned long>(left));
    fraction = pool.capacityBytes() ? static_cast<float>(pool.usedBytes()) /
                                          static_cast<float>(pool.capacityBytes())
                                    : 0.0f;
  }
  ui::drawBar(canvas, {x, footY, w, 10}, fraction, fill, ui::kPanel);
  canvas.text({x + 3, footY, w - 6, 10}, foot, ui::kText, ui::Font::Small, ui::Align::Left);

  const ui::Rect list{x, body.y + 13, w, footY - body.y - 15};
  if (count_ < 0) {
    canvas.text({list.x, list.y + 20, list.w, 12},
                backend_.sdReady() ? "No /samples folder on the card" : "No SD card",
                ui::kTextDim, ui::Font::Small, ui::Align::Center);
    return;
  }
  if (count_ == 0) {
    canvas.text({list.x, list.y + 20, list.w, 12}, "No WAV files here", ui::kTextDim,
                ui::Font::Small, ui::Align::Center);
    return;
  }
  const int visible = std::max(1, list.h / kRowHeight);
  if (selected_ < scroll_) scroll_ = selected_;
  if (selected_ >= scroll_ + visible) scroll_ = selected_ - visible + 1;
  for (int row = 0; row < visible && scroll_ + row < count_; ++row) {
    const int i = scroll_ + row;
    const FileInfo& f = files_[i];
    const int y = list.y + row * kRowHeight;
    const bool sel = i == selected_;
    if (sel) canvas.fillRect(list.x - 2, y, list.w + 4, kRowHeight, ui::kPanelHi);
    char right[16] = "";
    uint8_t rightColor = ui::kTextDim;
    const int index = poolIndexOf(i);
    if (f.folder) {
      std::snprintf(right, sizeof(right), ">");
    } else if (index >= 0) {
      formatSeconds(pool.entry(index).frames, poolHz(pool.entry(index).rate), right, sizeof(right));
      rightColor = ui::kText;
    } else {
      formatSize(f.size, right, sizeof(right));
    }
    const int rightW = ui::Canvas::textWidth(right, ui::Font::Small);
    canvas.text({list.x + list.w - rightW, y + 1, rightW, 9}, right, rightColor, ui::Font::Small,
                ui::Align::Right);
    // A dot for what's in the pool, and a bar for what's playing.
    if (i == playing_) {
      canvas.fillRect(list.x, y + 2, 3, 7, ui::kAccent);
    } else if (index >= 0) {
      canvas.fillRect(list.x, y + 4, 3, 3, ui::kGood);
    }
    char name[48];
    if (f.folder) {
      std::snprintf(name, sizeof(name), "%s/", f.name);
    } else {
      displayName(f.name, name, sizeof(name));
    }
    canvas.text(list.x + 6, y + 2, name, f.folder ? ui::kInfo : (sel ? ui::kWhite : ui::kText),
                ui::Font::Small, list.w - rightW - 12);
  }
  // A scroll bar when it doesn't all fit.
  if (count_ > visible) {
    const int barH = std::max(6, list.h * visible / count_);
    const int barY = list.y + (list.h - barH) * scroll_ / std::max(1, count_ - visible);
    canvas.fillRect(list.right() + 1, barY, 2, barH, ui::kLine);
  }
}

}  // namespace sistra
