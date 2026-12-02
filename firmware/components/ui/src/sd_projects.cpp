#include "ui/sd_projects.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

#include "ui/app.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace ui {

// ---- The list ----

void SdProjectListScreen::open(App& app) {
  if (!names_) names_.reset(new (std::nothrow) SeqBackend::SdName[kMax]);
  if (!names_) {
    app.toast("Out of memory");
    return;
  }
  count_ = owner_.backend().listSdProjects(names_.get(), kMax);
  selected_ = 0;
  scroll_ = 0;
  app.push(this);
}

bool SdProjectListScreen::onKey(const KeyAction& key, App& app) {
  if (count_ <= 0) return false;
  if (key.action == Action::Up || key.action == Action::Down) {
    selected_ = std::clamp(selected_ + (key.action == Action::Up ? -1 : 1), 0, count_ - 1);
    return true;
  }
  if (key.action == Action::Enter) {
    char question[48];
    std::snprintf(question, sizeof(question), "Replace this project with %s?",
                  names_[selected_].text);
    app.confirm(question, this, 0);
    return true;
  }
  return false;
}

void SdProjectListScreen::onConfirm(int, App& app) {
  char text[48];
  const char* name = names_[selected_].text;
  if (owner_.loadSd(name)) {
    if (owner_.openedNote(text, sizeof(text))) {
      app.toast(text, 2500);
    } else {
      std::snprintf(text, sizeof(text), "Opened %s", name);
      app.toast(text);
    }
    app.pop();
  } else {
    std::snprintf(text, sizeof(text), "Couldn't open %s", name);
    app.toast(text, 2500);
  }
}

void SdProjectListScreen::draw(Canvas& canvas, const Rect& body, App&) {
  if (count_ <= 0) {
    canvas.text({body.x, body.y + 30, body.w, 12}, count_ < 0 ? "No SD card" : empty_, kTextDim,
                Font::Small, Align::Center);
    return;
  }
  ListRow rows[kMax];
  for (int i = 0; i < count_; ++i) {
    rows[i] = ListRow{};
    rows[i].label = names_[i].text;
    rows[i].opens = true;
    if (std::strcmp(names_[i].text, owner_.sdName()) == 0) {
      std::snprintf(rows[i].value, sizeof(rows[i].value), "open now");
      rows[i].valueColor = kGood;
    }
  }
  drawList(canvas, body.inset(2), rows, count_, selected_, scroll_);
}

// ---- Saving ----

void SdProjectSaver::ask(App& app, Screen* screen, int id) {
  app.editText("Save as", owner_.sdName(), screen, id, kSdNameLength);
}

void SdProjectSaver::onText(const char* text, App& app, Screen* screen, int id) {
  if (cleanProjectName(text, pendingName_, sizeof(pendingName_)) == 0) {
    app.toast("Needs a name");
    return;
  }
  const int size = owner_.backend().sdProjectSize(pendingName_);
  if (size >= 0 && std::strcmp(pendingName_, owner_.sdName()) != 0) {
    char question[48];
    std::snprintf(question, sizeof(question), "Replace %s on the SD card?", pendingName_);
    app.confirm(question, screen, id);
    return;
  }
  save(app);
}

void SdProjectSaver::save(App& app) {
  char text[32];
  if (owner_.saveSd(pendingName_)) {
    std::snprintf(text, sizeof(text), "Saved %s", pendingName_);
    app.toast(text);
  } else {
    app.toast(owner_.backend().listSdProjects(nullptr, 0) < 0 ? "No SD card" : "Couldn't save it",
              2500);
  }
}

}  // namespace ui
