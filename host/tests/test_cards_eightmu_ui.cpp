#include <cstring>

#include "../tools/fake_eightmu.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "cards/eightmu_screens.h"
#include "cards/screens.h"
#include "test.h"
#include "ui/app.h"

using namespace cards;

namespace {

cards::eightmu::Config sampleConfig() {
  cards::eightmu::Config c;
  c.major = 2;
  c.minor = 1;
  c.patch = 0;
  c.samd21 = false;
  c.ledFlash = true;
  c.midiThru = true;
  c.bankIndex = 0;
  for (int i = 0; i < eightmu::kAnalogControls; ++i) {
    c.bank.usb[i] = {1, static_cast<uint8_t>(34 + i)};
    c.bank.trs[i] = {1, static_cast<uint8_t>(34 + i)};
  }
  for (int i = 0; i < eightmu::kButtons; ++i) {
    c.bank.usbButtons[i] = {1, 0, static_cast<uint8_t>(36 + i), 100};
    c.bank.trsButtons[i] = {1, 0, static_cast<uint8_t>(36 + i), 100};
  }
  return c;
}

ui::KeyAction action(ui::Action a, bool big = false) {
  ui::KeyAction k;
  k.action = a;
  k.big = big;
  return k;
}

struct Rig {
  FakeSystem system;
  FakeEightMu eightMu;
  ui::App app{system, {kBadge, false, false, ui::Manual::Workshop}};
  EightMuScreen page{eightMu};
  ui::Canvas canvas;
  uint32_t now = 1000;

  Rig() {
    app.addPage(&page);
    app.tick(now);
  }
  void keys(const char* script) {
    for (const ui::RawKey& k : parseKeys(script)) {
      app.handleKey(k);
      tick();
    }
  }
  void tick() {
    now += 50;
    app.tick(now);
  }
  void draw() { app.draw(canvas); }
};

}  // namespace

TEST(cards_ui_8mu_control_screen_steps_and_clamps) {
  FakeSystem system;
  ui::App app{system, {kBadge, false, false, ui::Manual::Workshop}};
  cards::eightmu::Config c = sampleConfig();
  ControlScreen screen;
  screen.begin(&c, 0);

  CHECK(screen.onKey(action(ui::Action::Right), app));
  CHECK_EQ(c.bank.usb[0].channel, 2);
  screen.onKey(action(ui::Action::Down), app);
  screen.onKey(action(ui::Action::Right), app);
  CHECK_EQ(c.bank.usb[0].cc, 35);
  screen.onKey(action(ui::Action::Down), app);
  screen.onKey(action(ui::Action::Right), app);
  CHECK_EQ(c.bank.trs[0].channel, 2);
  screen.onKey(action(ui::Action::Down), app);
  screen.onKey(action(ui::Action::Right, true), app);
  CHECK_EQ(c.bank.trs[0].cc, 44);  // Shift adds ten.

  c.bank.usb[0].channel = 16;
  screen.begin(&c, 0);
  screen.onKey(action(ui::Action::Right), app);
  CHECK_EQ(c.bank.usb[0].channel, 16);
}

TEST(cards_ui_8mu_button_and_options_screens_edit) {
  FakeSystem system;
  ui::App app{system, {kBadge, false, false, ui::Manual::Workshop}};
  cards::eightmu::Config c = sampleConfig();

  ButtonScreen button;
  button.begin(&c, 0);
  button.onKey(action(ui::Action::Right), app);
  CHECK_EQ(c.bank.usbButtons[0].channel, 2);
  button.onKey(action(ui::Action::Down), app);
  button.onKey(action(ui::Action::Right), app);
  CHECK_EQ(c.bank.usbButtons[0].mode, 1);
  button.onKey(action(ui::Action::Down), app);
  button.onKey(action(ui::Action::Right, true), app);
  CHECK_EQ(c.bank.usbButtons[0].paramA, 46);

  EightMuOptionsScreen options;
  c.ledFlash = true;
  c.controllerFlip = false;
  c.midiThru = true;
  c.trsMode = 0;
  options.begin(&c);
  options.onKey(action(ui::Action::Right), app);
  CHECK(!c.ledFlash);
  options.onKey(action(ui::Action::Down), app);
  options.onKey(action(ui::Action::Right), app);
  CHECK(c.controllerFlip);
  options.onKey(action(ui::Action::Down), app);
  options.onKey(action(ui::Action::Right), app);
  CHECK(!c.midiThru);
  options.onKey(action(ui::Action::Down), app);
  options.onKey(action(ui::Action::Right), app);
  CHECK_EQ(c.trsMode, 1);
}

TEST(cards_ui_8mu_page_writes_edits_and_reads_back) {
  Rig r;
  r.eightMu.setConfig(sampleConfig());
  r.tick();

  // Down past the info status to Faders & motion, open it, then Fader 1.
  r.keys("down enter enter right back back");
  CHECK_EQ(r.app.stackDepth(), 0);
  // Down through Buttons, Options, Monitor and the two backup rows to Write, confirm.
  r.keys("down down down down down down enter right enter");
  CHECK_EQ(r.eightMu.writes, 1);
  CHECK_EQ(r.eightMu.lastWritten.bank.usb[0].channel, 2);
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_8mu_page_switches_bank_and_asks_before_discarding_edits) {
  Rig r;
  r.eightMu.setConfig(sampleConfig());
  r.tick();

  r.keys("right");
  CHECK_EQ(r.eightMu.bankChanges, 1);
  CHECK_EQ(r.eightMu.lastBank, 1);

  // Edit Fader 1, then try a bank change: it asks first.
  r.keys("down enter enter right back back");
  r.keys("up up up up right");
  CHECK_EQ(r.eightMu.bankChanges, 1);
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("right enter");
  CHECK_EQ(r.eightMu.bankChanges, 2);
  CHECK_EQ(r.eightMu.lastBank, 2);
}

TEST(cards_ui_8mu_page_opens_the_monitor) {
  Rig r;
  r.eightMu.setConfig(sampleConfig());
  r.tick();
  r.eightMu.st.values[0] = 99;
  r.eightMu.st.valuesSeen[0] = true;
  r.keys("down down down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(std::strcmp(r.app.top()->title(), "8mu monitor") == 0);
  r.draw();
  r.keys("down");
  r.draw();
}

TEST(cards_ui_8mu_page_saves_and_loads_all_banks) {
  Rig r;
  r.eightMu.setConfig(sampleConfig());
  r.tick();
  // Bank, Faders, Buttons, Options, Monitor, Save all.
  r.keys("down down down down down enter right enter");
  CHECK_EQ(r.eightMu.saves, 1);
  CHECK_EQ(r.app.stackDepth(), 0);
  // Next row is Load all.
  r.keys("down enter right enter");
  CHECK_EQ(r.eightMu.loads, 1);
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_8mu_page_reloads_and_reports_no_device) {
  Rig r;
  r.eightMu.setConfig(sampleConfig());
  r.tick();
  // Bank, Faders, Buttons, Options, Monitor, Save all, Load all, Write, Reload.
  r.keys("down down down down down down down down down enter");
  CHECK_EQ(r.eightMu.reloads, 1);

  r.eightMu.st.midi = false;
  r.tick();
  r.keys("enter");
  CHECK_EQ(r.eightMu.reloads, 1);  // no device: nothing was sent
  r.draw();
}
