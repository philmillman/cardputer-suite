#pragma once
#include <cstdint>

#include "clack/key_player.h"
#include "clack/looper.h"
#include "clack/params.h"
#include "clack/songs.h"
#include "sistra/system_page.h"
#include "ui/app.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace clack {

// The word in the header's pill.
constexpr const char* kBadge = "clack";
constexpr const char* kName = "Clackputer";
constexpr const char* kVersion = ui::kClackputerVersion;

// How Clackputer sets up the App: one mode, its own manual, and Fn+1-8 for solos.
constexpr ui::AppOptions kAppOptions{kBadge, false, true, ui::Manual::Clackputer, true};

enum PageIndex { kLoopsPage, kLoopPage, kMixerPage, kMasterPage, kSongPage, kSystemPage };

// What the pages work on.
struct Desk {
  Params& params;
  const Looper& looper;
  Songs& songs;
  Board& board;
};

// The eight loops as rings, turning clockwise past a needle at the top, with a mark for each
// hit. The keys that play never reach it (see KeyPlayer); what does is volume, kit, mute,
// solo, undo, and picking a loop with Fn and the arrows. Enter opens the loop's settings.
class LoopsPage : public ui::Screen {
 public:
  explicit LoopsPage(Desk& desk) : desk_(desk) {}
  const char* title() const override { return "loops"; }
  bool playView() const override { return true; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  void drawStrip(ui::Canvas& canvas, const ui::Rect& r, ui::App& app);
  void drawRing(ui::Canvas& canvas, const ui::Rect& cell, int loop, ui::App& app);

  Desk& desk_;
  uint32_t seenStrikes_[kLoops] = {};
  uint32_t flashUntil_[kLoops] = {};
  uint32_t levelUntil_ = 0;  // the strip shows the volume just changed
};

// A row of a settings page: a loop's setting, a song's, or something Enter does.
struct Item {
  enum Kind : uint8_t { OfLoop, OfSong, Does };
  Kind kind;
  uint8_t id;
  const char* label = nullptr;  // the setting's own when null
};
constexpr Item item(LoopParam p) { return {Item::OfLoop, static_cast<uint8_t>(p)}; }
constexpr Item item(SongParam p) { return {Item::OfSong, static_cast<uint8_t>(p)}; }
constexpr Item item(const char* label, uint8_t id) { return {Item::Does, id, label}; }

// Settings in a list: up and down move, - and = or left and right change, Enter steps
// through a setting's choices or does what the row says.
class SettingsPage : public ui::Screen {
 public:
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 protected:
  static constexpr int kMaxItems = 24;
  SettingsPage(Desk& desk, const Item* items, int count) : desk_(desk), items_(items), count_(count) {}

  // What's under the list's own rows: how much room to leave at the top, and what to put there.
  virtual int headRoom() const { return 0; }
  virtual void drawHead(ui::Canvas&, const ui::Rect&, ui::App&) {}
  virtual void describe(int id, ui::ListRow& row) { (void)id, (void)row; }
  virtual void act(int id, ui::App& app) { (void)id, (void)app; }
  // Whether a setting does anything as things are.
  virtual bool matters(const Item& item) const;

  Desk& desk_;
  int selected_ = 0;

 private:
  void build(ui::ListRow* rows);
  void change(int direction, bool big, bool wrap);

  const Item* items_;
  int count_;
  int scroll_ = 0;
};

// The selected loop's settings.
class LoopPage : public SettingsPage {
 public:
  explicit LoopPage(Desk& desk);
  const char* title() const override;
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

 protected:
  int headRoom() const override { return 14; }
  void drawHead(ui::Canvas& canvas, const ui::Rect& r, ui::App& app) override;
  void describe(int id, ui::ListRow& row) override;
  void act(int id, ui::App& app) override;

 private:
  mutable char title_[8] = "";
};

// The loops' volumes side by side, with their meters, and the selected one's sends.
class MixerPage : public ui::Screen {
 public:
  explicit MixerPage(Desk& desk) : desk_(desk) {}
  const char* title() const override { return "mixer"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  enum Row { kFaders, kEcho, kReverb, kMaster, kRowCount };
  Desk& desk_;
  int selected_ = kFaders;
  int scroll_ = 0;
  float shown_[kLoops] = {};  // the meters, which fall slowly
};

// What the whole mix goes through, and what tilting and shaking do.
class MasterPage : public SettingsPage {
 public:
  explicit MasterPage(Desk& desk);
  const char* title() const override { return "master"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;

 protected:
  bool matters(const Item& item) const override;
};

// The sixteen places for songs. Enter opens one or saves into an empty one, s saves the song
// in hand there, n renames, Del deletes.
class SongsPage : public ui::Screen {
 public:
  explicit SongsPage(Desk& desk) : desk_(desk) {}
  const char* title() const override { return "songs"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;
  void onText(int id, const char* text, ui::App& app) override;

  void select(int slot) { selected_ = slot < 0 ? 0 : slot; }
  // Asks first if the music's playing.
  void save(int slot, ui::App& app);

 private:
  enum Ask { kStopAndSave = 1, kReplace, kLose, kErase, kName, kStopToName };
  void askName(ui::App& app);
  void finishSave(ui::App& app);
  void open(ui::App& app);

  Desk& desk_;
  int selected_ = 0;
  int scroll_ = 0;
  char pending_[Songs::kNameLength + 1] = "";
};

// The song: opening and saving, tempo, how it records, and MIDI.
class SongPage : public SettingsPage {
 public:
  explicit SongPage(Desk& desk);
  const char* title() const override { return "song"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

 protected:
  void describe(int id, ui::ListRow& row) override;
  void act(int id, ui::App& app) override;
  bool matters(const Item& item) const override;

 private:
  SongsPage songs_;
};

// All of them, in order.
struct Pages {
  explicit Pages(const Desk& d) : desk(d) {}
  void addTo(ui::App& app);
  // Which keys play on what's showing now.
  Focus focus(ui::App& app);

  Desk desk;
  LoopsPage loops{desk};
  LoopPage loop{desk};
  MixerPage mixer{desk};
  MasterPage master{desk};
  SongPage song{desk};
  sistra::SystemPage system{nullptr, kVersion, false, "Josh Comeau"};
};

}  // namespace clack
