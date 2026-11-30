#include "cards/net_screens.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "cards/screens.h"
#include "screen_util.h"
#include "ui/app.h"
#include "ui/theme.h"

namespace cards {
namespace {

using ui::Align;
using ui::Canvas;
using ui::Font;
using ui::Rect;

using detail::centered;
using detail::clampInt;
using detail::copyText;
using detail::headline;
using detail::kParagraphGap;
using detail::line;
using detail::scrollMark;

constexpr int kPasswordId = 1;
constexpr int kHintHeight = 10;
// How much of a value fits in a list row, and in one that also has a '>'.
constexpr int kValueChars = 20;
constexpr int kOpensValueChars = 17;

// "strong", "fair" or "weak", coloured as M5Stack's scan app does.
const char* signalWord(int rssi, uint8_t& color) {
  if (rssi > -60) {
    color = ui::kGood;
    return "strong";
  }
  if (rssi > -70) {
    color = ui::kWarn;
    return "fair";
  }
  color = ui::kBad;
  return "weak";
}

// `text` in at most `maxChars` characters, ending in ".." when it was cut.
void cut(char* out, size_t size, const char* text, int maxChars) {
  const int length = static_cast<int>(std::strlen(text));
  if (length <= maxChars) {
    copyText(out, size, text);
  } else {
    std::snprintf(out, size, "%.*s..", std::max(0, maxChars - 2), text);
  }
}

}  // namespace

// ---- Job ----

void NetJobScreen::begin() { job_ = net_.netJob(); }

void NetJobScreen::tick(uint32_t nowMs, ui::App& app) {
  (void)nowMs;
  (void)app;
  job_ = net_.netJob();
}

bool NetJobScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  // Nothing leaves the screen while the job is still going.
  if (job_.running) return true;
  if (key.action == ui::Action::Enter) {
    app.pop();
    return true;
  }
  return false;
}

namespace {

void drawRunning(Canvas& canvas, const Rect& body, const NetJob& job) {
  // Drawn over the screen beneath, so it covers all of the body.
  canvas.fillRect(body, ui::kBg);
  const char* what = "Working";
  bool progress = false;
  switch (job.kind) {
    case NetJobKind::Join: what = "Joining"; break;
    case NetJobKind::Update:
      what = "Updating the catalogue";
      progress = true;
      break;
    case NetJobKind::Download:
      what = "Fetching";
      progress = true;
      break;
    case NetJobKind::Readme: what = "Fetching the README"; break;
    case NetJobKind::Scan: what = "Looking for networks"; break;
    case NetJobKind::None: break;
  }
  int y = headline(canvas, body.y + 4, what, ui::kText);
  if (job.name[0]) {
    line(canvas, ui::kMargin, y, job.name, ui::kAccent);
    y += 16;
  }
  if (progress) {
    char done[8];
    char total[8];
    formatBytes(job.done, done, sizeof(done));
    formatBytes(job.total, total, sizeof(total));
    if (job.total > 0) {
      const int percent = static_cast<int>(
          std::min<uint64_t>(100, static_cast<uint64_t>(job.done) * 100 / job.total));
      const Rect track{ui::kMargin, y, 190, 8};
      ui::drawBar(canvas, track, static_cast<float>(percent) / 100.0f, ui::kAccent, ui::kLine);
      char text[8];
      std::snprintf(text, sizeof(text), "%d%%", percent);
      canvas.text(track.right() + 8, y, text, ui::kText, Font::Small);
      char sizes[24];
      std::snprintf(sizes, sizeof(sizes), "%s of %s", done, total);
      line(canvas, ui::kMargin, y + 14, sizes, ui::kText);
    } else if (job.done > 0) {
      line(canvas, ui::kMargin, y, done, ui::kText);
    }
  }
  line(canvas, ui::kMargin, body.bottom() - 12, "This can take a minute", ui::kTextDim);
}

void drawDone(Canvas& canvas, const Rect& body, const NetJob& job) {
  const char* what = "Done";
  switch (job.kind) {
    case NetJobKind::Join: what = "Joined"; break;
    case NetJobKind::Update: what = job.unchanged ? "Already up to date" : "Catalogue updated"; break;
    case NetJobKind::Download: what = "Fetched"; break;
    case NetJobKind::Readme: what = "Fetched the README"; break;
    case NetJobKind::Scan: what = "Looked"; break;
    case NetJobKind::None: break;
  }
  int y = headline(canvas, body.y + 4, what, ui::kGood);
  if (job.name[0]) {
    line(canvas, ui::kMargin, y, job.name, ui::kText);
    y += 16;
  }
  if (job.kind == NetJobKind::Download) line(canvas, ui::kMargin, y, "It's on the SD card now.", ui::kText);
  line(canvas, ui::kMargin, body.bottom() - 12, "Enter: done", ui::kTextDim);
}

void drawFailed(Canvas& canvas, const Rect& body, const NetJob& job) {
  const int y = headline(canvas, body.y + 4, netErrorText(job.error), ui::kBad);
  char text[56];
  const char* advice = "";
  switch (job.error) {
    case NetError::NoNetwork: advice = "Join a network first, on the Network page."; break;
    case NetError::NotFound: advice = "That network isn't in range any more."; break;
    case NetError::WrongPassword: advice = "Check the password and try again."; break;
    case NetError::JoinFailed: advice = "Move closer to the router and try again."; break;
    case NetError::NoMemory: advice = "Restart the Cardputer and try again."; break;
    case NetError::Connection:
      advice = "Check the network is on the internet, and try again.";
      break;
    case NetError::Server:
      std::snprintf(text, sizeof(text), "It answered %d. Try again later.", job.httpStatus);
      advice = text;
      break;
    case NetError::SdCard: advice = "Check the SD card is in and has room."; break;
    case NetError::Damaged:
      advice = "It didn't match the catalogue. Try again, or update the catalogue first.";
      break;
    case NetError::None: break;
  }
  drawWrapped(canvas, {ui::kMargin, y, body.w - 2 * ui::kMargin, body.bottom() - 16 - y}, advice,
              ui::kText);
  line(canvas, ui::kMargin, body.bottom() - 12, "Enter: back", ui::kTextDim);
}

}  // namespace

void NetJobScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  switch (stage()) {
    case Stage::Running: drawRunning(canvas, body, job_); break;
    case Stage::Done: drawDone(canvas, body, job_); break;
    case Stage::Failed: drawFailed(canvas, body, job_); break;
  }
}

// ---- Networks ----

void NetworksScreen::begin() {
  net_.startScan();
  selected_ = 0;
  scroll_ = 0;
}

void NetworksScreen::join(const char* password, ui::App& app) {
  if (net_.startJoin(ssid_, password)) {
    job_.begin();
    app.push(&job_);
  } else {
    app.toast("Busy, try again");
  }
}

void NetworksScreen::onText(int id, const char* text, ui::App& app) {
  if (id == kPasswordId) join(text, app);
}

namespace {

// Whether the screen is showing a list of networks, as against a message.
bool listShowing(const NetJob& job, int count) {
  if (job.kind == NetJobKind::Scan && (job.running || job.error != NetError::None)) return false;
  return count > 0;
}

}  // namespace

bool NetworksScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  const NetJob job = net_.netJob();
  const int count = std::min(net_.networkCount(), kMaxNetworks);
  const bool list = listShowing(job, count);
  const bool scanning = job.kind == NetJobKind::Scan && job.running;
  if (list) selected_ = clampInt(selected_, 0, count - 1);
  const int page = std::max(1, visible_);
  switch (key.action) {
    case ui::Action::Up:
      if (list) selected_ = std::max(0, selected_ - 1);
      return true;
    case ui::Action::Down:
      if (list) selected_ = std::min(count - 1, selected_ + 1);
      return true;
    case ui::Action::Left:
      if (list) selected_ = std::max(0, selected_ - page);
      return true;
    case ui::Action::Right:
      if (list) selected_ = std::min(count - 1, selected_ + page);
      return true;
    case ui::Action::Enter: {
      Network network;
      if (!list || !net_.network(selected_, network)) return true;
      copyText(ssid_, sizeof(ssid_), network.ssid);
      const NetStatus status = net_.net();
      if (network.open) {
        join("", app);
      } else if (status.saved[0] != '\0' && std::strcmp(status.saved, network.ssid) == 0) {
        join(nullptr, app);
      } else {
        app.editText("Password", "", this, kPasswordId, kMaxPassword);
      }
      return true;
    }
    case ui::Action::Char:
      if (!key.pressed || (key.ch != 'r' && key.ch != 'R')) return false;
      if (scanning) return true;
      if (net_.startScan()) {
        selected_ = 0;
        scroll_ = 0;
      } else {
        app.toast("Busy, try again");
      }
      return true;
    default:
      return false;
  }
}

void NetworksScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  const NetJob job = net_.netJob();
  const int count = std::min(net_.networkCount(), kMaxNetworks);
  const int mid = body.y + body.h / 2;
  auto message = [&](const char* title, uint8_t color, const char* hint) {
    centered(canvas, body, mid - 20, title, color);
    canvas.text({body.x, mid + 2, body.w, 10}, hint, ui::kTextDim, Font::Small, Align::Center);
  };
  if (job.kind == NetJobKind::Scan && job.running) {
    // One to three dots, padded so the words don't shift as they come and go.
    const int dots = 1 + static_cast<int>((app.now() / 400) % 3);
    char text[32];
    std::snprintf(text, sizeof(text), "Looking for networks%.*s%.*s", dots, "...", 3 - dots,
                  "   ");
    centered(canvas, body, mid - 8, text, ui::kText);
    return;
  }
  if (job.kind == NetJobKind::Scan && job.error != NetError::None) {
    message(netErrorText(job.error), ui::kBad, "R: look again");
    return;
  }
  if (count == 0) {
    message("No networks found", ui::kText, "R: look again");
    return;
  }
  selected_ = clampInt(selected_, 0, count - 1);

  const Rect all = body.inset(2);
  const Rect area{all.x, all.y, all.w, all.h - kHintHeight};
  const int visible = std::max(1, area.h / ui::kListRowHeight);
  visible_ = visible;
  if (selected_ < scroll_) scroll_ = selected_;
  if (selected_ >= scroll_ + visible) scroll_ = selected_ - visible + 1;
  scroll_ = clampInt(scroll_, 0, std::max(0, count - visible));

  // Only the rows in view are built.
  constexpr int kMaxVisible = 9;
  const int shown = std::min({visible, count - scroll_, kMaxVisible});
  const bool scrolls = count > visible;
  const Rect list{area.x, area.y, area.w - (scrolls ? 5 : 0), area.h};
  const NetStatus status = net_.net();
  ui::ListRow rows[kMaxVisible];
  char labels[kMaxVisible][sizeof(Network::ssid)];
  char prefixes[kMaxVisible][6];
  for (int i = 0; i < shown; ++i) {
    Network network;
    if (!net_.network(scroll_ + i, network)) network = Network{};
    const bool saved = status.saved[0] != '\0' && std::strcmp(status.saved, network.ssid) == 0;
    prefixes[i][0] = '\0';
    if (saved) {
      copyText(prefixes[i], sizeof(prefixes[i]), "saved");
    } else if (network.open) {
      copyText(prefixes[i], sizeof(prefixes[i]), "open");
    }
    char* value = rows[i].value;
    const char* word = signalWord(network.rssi, rows[i].valueColor);
    std::snprintf(value, sizeof(rows[i].value), "%s%s%s", prefixes[i], prefixes[i][0] ? " " : "",
                  word);
    // A name too long for its row is cut here, so it never runs under the value.
    const int valueWidth = Canvas::textWidth(value, Font::Small) + 8;
    const int room = std::max(list.w * 45 / 100, list.w - 4 - valueWidth) - 6;
    cut(labels[i], sizeof(labels[i]), network.ssid, std::max(1, room / Canvas::charWidth(Font::Small)));
    rows[i].label = labels[i];
  }
  int local = 0;
  ui::drawList(canvas, list, rows, shown, selected_ - scroll_, local);
  // The word before the strength is dim, over the same text drawn in its colour.
  for (int i = 0; i < shown; ++i) {
    if (!prefixes[i][0]) continue;
    const int x = list.right() - 4 - Canvas::textWidth(rows[i].value, Font::Small);
    canvas.text({x, list.y + i * ui::kListRowHeight, Canvas::textWidth(prefixes[i], Font::Small),
                 ui::kListRowHeight - 1},
                prefixes[i], ui::kTextDim, Font::Small, Align::Left);
  }
  if (scrolls) scrollMark(canvas, area, visible, ui::kListRowHeight, count, scroll_);
  line(canvas, ui::kMargin, area.bottom() + 2, "Enter: join   R: look again", ui::kTextDim);
}

// ---- Network ----

int NetworkScreen::build(ui::ListRow* rows) {
  for (int i = 0; i < kRowCount; ++i) rows[i] = ui::ListRow{};
  const NetStatus status = net_.net();

  ui::ListRow& wifi = rows[kStatus];
  wifi.label = "WiFi";
  wifi.info = true;
  switch (status.state) {
    case NetState::Off:
      copyText(wifi.value, sizeof(wifi.value), "off");
      wifi.valueColor = ui::kTextDim;
      break;
    case NetState::On:
      copyText(wifi.value, sizeof(wifi.value), "on, not joined");
      wifi.valueColor = ui::kText;
      break;
    case NetState::Joining: {
      char name[sizeof(status.ssid)];
      cut(name, sizeof(name), status.ssid, kValueChars - 8);
      std::snprintf(wifi.value, sizeof(wifi.value), "joining %s", name);
      wifi.valueColor = ui::kWarn;
      break;
    }
    case NetState::Joined: {
      uint8_t unused;
      const char* word = signalWord(status.rssi, unused);
      const int length = static_cast<int>(std::strlen(status.ssid));
      if (length + 1 + static_cast<int>(std::strlen(word)) <= kValueChars) {
        std::snprintf(wifi.value, sizeof(wifi.value), "%s %s", status.ssid, word);
      } else {
        cut(wifi.value, sizeof(wifi.value), status.ssid, kValueChars);
      }
      wifi.valueColor = ui::kGood;
      break;
    }
  }

  ui::ListRow& join = rows[kJoin];
  join.label = "Join a network";
  join.opens = true;
  if (status.saved[0] != '\0' && status.state != NetState::Joined) {
    cut(join.value, sizeof(join.value), status.saved, kOpensValueChars);
    join.valueColor = ui::kTextDim;
  }

  rows[kUpdate].label = "Update the catalogue";
  rows[kUpdate].opens = true;
  if (status.state == NetState::Off) return kOff;
  rows[kOff].label = "Turn WiFi off";
  return kRowCount;
}

bool NetworkScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  const int count = build(rows);
  selected_ = clampInt(selected_, 0, count - 1);
  if (ui::moveSelection(key, rows, count, selected_)) return true;
  if (key.action != ui::Action::Enter) return false;
  switch (selected_) {
    case kJoin:
      networks_.begin();
      app.push(&networks_);
      break;
    case kUpdate:
      if (net_.startUpdate()) {
        job_.begin();
        app.push(&job_);
      } else {
        app.toast("Busy, try again");
      }
      break;
    case kOff:
      net_.wifiOff();
      app.toast("WiFi off");
      // The row goes with the radio.
      selected_ = kUpdate;
      break;
    default: break;
  }
  return true;
}

void NetworkScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  ui::ListRow rows[kRowCount];
  const int count = build(rows);
  selected_ = clampInt(selected_, 0, count - 1);
  const Rect area = body.inset(2);
  ui::drawList(canvas, area, rows, count, selected_, scroll_);
  const int y = area.y + count * ui::kListRowHeight + 6;
  if (body.bottom() - y >= 2 * detail::kLineStep) {
    drawWrapped(canvas, {ui::kMargin, y, body.w - 2 * ui::kMargin, body.bottom() - y},
                "WiFi turns off by itself while a card is written", ui::kTextDim);
  }
}

}  // namespace cards
