#pragma once
#include <cstdint>

#include "cards/net_model.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace cards {

// Shows a network job going: joining, updating the catalogue, fetching a firmware. Pushed
// by whichever screen started the job, right after it started.
//
//   Running  What it's doing, and for Update and Download a bar with how much has come.
//            Takes every key, so the job can't be left half watched.
//   Done     What happened: "Joined", "Catalogue updated", "Already up to date",
//            "Fetched". Enter or Back leaves.
//   Failed   What went wrong and what to try. Enter or Back leaves.
class NetJobScreen : public ui::Screen {
 public:
  explicit NetJobScreen(NetModel& net) : net_(net) {}

  // Call before pushing, after the job was started.
  void begin();

  const char* title() const override { return "Network"; }
  bool overlay() const override { return job_.running; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

  const NetJob& job() const { return job_; }
  // What the screen is showing: a job going, one that worked, or one that didn't.
  enum class Stage : uint8_t { Running, Done, Failed };
  Stage stage() const {
    return job_.running ? Stage::Running : (job_.error == NetError::None ? Stage::Done
                                                                         : Stage::Failed);
  }

 private:
  NetModel& net_;
  NetJob job_;
};

// The networks in range. Enter on one joins it, asking for a password first unless it's
// open or it's the one remembered. R looks again.
class NetworksScreen : public ui::Screen {
 public:
  NetworksScreen(NetModel& net, NetJobScreen& job) : net_(net), job_(job) {}

  // Call before pushing. Starts a scan.
  void begin();

  const char* title() const override { return "Networks"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onText(int id, const char* text, ui::App& app) override;

  int selected() const { return selected_; }
  // The network a password was last asked for, or one was joined without asking.
  const char* ssid() const { return ssid_; }

 private:
  void join(const char* password, ui::App& app);

  NetModel& net_;
  NetJobScreen& job_;
  int selected_ = 0;
  int scroll_ = 0;
  int visible_ = 8;  // list rows the last draw had room for
  char ssid_[33] = "";  // the one a password is being asked for
};

// WiFi: what it's on, joining a network, updating the catalogue, turning it off. A page.
class NetworkScreen : public ui::Screen {
 public:
  explicit NetworkScreen(NetModel& net) : net_(net), job_(net), networks_(net, job_) {}

  const char* title() const override { return "Network"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

  // For a screen elsewhere that starts a network job and wants it shown.
  NetJobScreen& jobScreen() { return job_; }
  NetworksScreen& networksScreen() { return networks_; }
  int selected() const { return selected_; }
  // The rows, in the order they are on the screen. The last is only there while the
  // radio is on: there's nothing to turn off otherwise.
  enum Row { kStatus, kJoin, kUpdate, kOff, kRowCount };

 private:
  // Fills `rows` and returns how many there are.
  int build(ui::ListRow* rows);

  NetModel& net_;
  NetJobScreen job_;
  NetworksScreen networks_;
  int selected_ = kJoin;
  int scroll_ = 0;
};

}  // namespace cards
