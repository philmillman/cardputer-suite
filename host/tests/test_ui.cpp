#include <algorithm>
#include <cmath>
#include <cstring>

#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "../../firmware/components/ui/src/manual_qr.h"
#include "synth/sting.h"
#include "test.h"
#include "ui/app.h"
#include "ui/battery.h"
#include "ui/canvas.h"
#include "ui/keys.h"
#include "ui/screens.h"
#include "ui/settings.h"
#include "ui/theme.h"

using namespace ui;

namespace {

KeyAction press(char key, bool fn = false, bool shift = false, bool playView = false) {
  RawKey raw;
  raw.key = key;
  raw.fn = fn;
  raw.shift = shift;
  return mapKey(raw, playView);
}

struct Rig {
  FakeSystem system;
  App app{system};
  PlaceholderScreen perform{"Perform", "Guitar Synth", ""};
  SystemScreen systemPage;
  uint32_t now = 1000;

  Rig() {
    app.addPage(&perform);
    app.addPage(&systemPage);
    app.tick(now);
  }
  void keys(const char* script) {
    for (const RawKey& k : parseKeys(script)) {
      app.handleKey(k);
      now += 50;
      app.tick(now);
    }
  }
};

}  // namespace

// ---- Key mapping ----

TEST(ui_keys_arrows) {
  CHECK(press(';').action == Action::Up);
  CHECK(press('.').action == Action::Down);
  CHECK(press(',').action == Action::Left);
  CHECK(press('/').action == Action::Right);
}

TEST(ui_keys_play_view_arrows_need_fn) {
  CHECK(press(';', false, false, true).action == Action::Char);
  CHECK(press(';', true, false, true).action == Action::Up);
  CHECK(press('/', true, false, true).action == Action::Right);
}

TEST(ui_keys_pages_and_globals) {
  const KeyAction page = press('3', true);
  CHECK(page.action == Action::Page);
  CHECK_EQ(page.page, 2);
  CHECK(press('3').action == Action::Char);
  CHECK(press(kKeyTab).action == Action::NextPage);
  CHECK(press(kKeyTab, false, true).action == Action::PrevPage);
  CHECK(press('x', true).action == Action::Panic);
  CHECK(press('`', true).action == Action::ModeMenu);
  CHECK(press('b', true).action == Action::Flasher);
  CHECK(press('h', true).action == Action::Manual);
  CHECK(press('h', true, false, true).action == Action::Manual);
  CHECK(press('`').action == Action::Back);
  CHECK(press(kKeyDelete).action == Action::Back);
  CHECK(press(kKeyEnter).action == Action::Enter);
}

TEST(ui_keys_inc_dec_big_steps) {
  CHECK(press('=').action == Action::Inc);
  CHECK(!press('=').big);
  CHECK(press('=', false, true).big);
  CHECK(press('-', true).action == Action::Dec);
  CHECK(press('-', true).big);
}

TEST(ui_keys_releases) {
  RawKey up;
  up.key = 'a';
  up.pressed = false;
  const KeyAction a = mapKey(up, true);
  CHECK(a.action == Action::Char);
  CHECK(!a.pressed);
  up.key = kKeyEnter;
  CHECK(mapKey(up, false).action == Action::None);
  CHECK(press(kKeyFn).action == Action::None);
  CHECK(press(kKeyShift).action == Action::None);
}

// ---- Settings ----

TEST(ui_settings_round_trip) {
  Settings in;
  in.mode = Mode::Lfo;
  in.usbRole = UsbRole::Host;
  in.volume = 0x9F;
  in.brightness = 80;
  uint8_t blob[kSettingsBlobSize];
  CHECK_EQ(encodeSettings(in, blob, sizeof(blob)), kSettingsBlobSize);
  Settings out;
  CHECK(decodeSettings(blob, sizeof(blob), out));
  CHECK(out.mode == Mode::Lfo);
  CHECK(out.usbRole == UsbRole::Host);
  CHECK_EQ(out.volume, 0x9F);
  CHECK_EQ(out.brightness, 80);
}

TEST(ui_settings_rejects_garbage) {
  const uint8_t junk[4] = {1, 2, 3, 4};
  Settings out;
  out.volume = 3;
  CHECK(!decodeSettings(junk, sizeof(junk), out));
  CHECK_EQ(out.volume, kVolumeUnity);
  CHECK(out.mode == Mode::GuitarSynth);
}

TEST(ui_settings_out_of_range_fields_get_defaults) {
  uint8_t blob[kSettingsBlobSize];
  encodeSettings(Settings{}, blob, sizeof(blob));
  blob[3] = 9;   // mode
  blob[4] = 7;   // role
  blob[6] = 0;   // brightness: would leave the screen dark
  Settings out;
  CHECK(decodeSettings(blob, sizeof(blob), out));
  CHECK(out.mode == Mode::GuitarSynth);
  CHECK(out.usbRole == UsbRole::Device);
  CHECK_EQ(out.brightness, 50);
}

TEST(ui_settings_short_blob_from_older_build) {
  const uint8_t blob[5] = {'B', 'M', 1, 1, 1};
  Settings out;
  CHECK(decodeSettings(blob, sizeof(blob), out));
  CHECK(out.mode == Mode::Sequencer);
  CHECK(out.usbRole == UsbRole::Host);
  CHECK_EQ(out.volume, kVolumeUnity);
}

// ---- Canvas ----

TEST(ui_canvas_text_width) {
  CHECK_EQ(Canvas::textWidth("", Font::Small), 0);
  CHECK_EQ(Canvas::textWidth("A", Font::Small), 5);
  CHECK_EQ(Canvas::textWidth("AB", Font::Small), 11);
  CHECK_EQ(Canvas::textWidth("AB", Font::Medium), 22);
}

TEST(ui_canvas_text_stops_at_max_width) {
  static Canvas c;
  c.clear(kBg);
  CHECK_EQ(c.text(0, 0, "ABCDEF", kText, Font::Small, 17), 18);  // 3 characters
  bool beyond = false;
  for (int y = 0; y < 8; ++y) {
    for (int x = 18; x < 40; ++x) beyond |= c.at(x, y) != kBg;
  }
  CHECK(!beyond);
}

TEST(ui_canvas_clip) {
  static Canvas c;
  c.clear(kBg);
  c.setClip({10, 10, 5, 5});
  c.fillRect(0, 0, 100, 100, kAccent);
  c.clearClip();
  CHECK_EQ(c.at(9, 10), kBg);
  CHECK_EQ(c.at(10, 10), kAccent);
  CHECK_EQ(c.at(14, 14), kAccent);
  CHECK_EQ(c.at(15, 14), kBg);
  c.fillRect(-5, -5, 3, 3, kAccent);  // fully off screen, mustn't crash
  c.fillRect(230, 130, 50, 50, kAccent);
  CHECK_EQ(c.at(239, 134), kAccent);
}

// ---- App ----

TEST(ui_app_tab_cycles_pages) {
  Rig r;
  CHECK_EQ(r.app.page(), 0);
  r.keys("tab");
  CHECK_EQ(r.app.page(), 1);
  r.keys("tab");
  CHECK_EQ(r.app.page(), 0);
  r.keys("stab");
  CHECK_EQ(r.app.page(), 1);
  r.keys("fn+1");
  CHECK_EQ(r.app.page(), 0);
  r.keys("fn+9");  // no such page
  CHECK_EQ(r.app.page(), 0);
}

TEST(ui_app_panic_reaches_system) {
  Rig r;
  r.keys("fn+x");
  CHECK_EQ(r.system.panics, 1);
}

TEST(ui_app_splash_ignores_keys) {
  Rig r;
  BayMudSplash splash;
  r.app.showSplash(&splash);
  r.keys("tab fn+x");
  CHECK_EQ(r.app.page(), 0);
  CHECK_EQ(r.system.panics, 0);
  r.app.dismissSplash();
  r.keys("tab");
  CHECK_EQ(r.app.page(), 1);
}

TEST(ui_app_splash_waiting_for_key_dismisses_on_any_key) {
  Rig r;
  BayMudSplash splash;
  r.app.showSplash(&splash);
  r.keys("tab");
  CHECK(r.app.splashShowing());
  splash.setWaitForKey(true);
  r.keys("q");
  CHECK(!r.app.splashShowing());
  // The key only dismissed the splash: no page change, and its release is swallowed.
  CHECK_EQ(r.app.page(), 0);
  RawKey release;
  release.key = 'q';
  release.pressed = false;
  r.app.handleKey(release);
  r.keys("tab");
  CHECK_EQ(r.app.page(), 1);
}

TEST(ui_app_splash_waiting_ignores_releases) {
  Rig r;
  BayMudSplash splash;
  splash.setWaitForKey(true);
  r.app.showSplash(&splash);
  // A key still held from before, let go during the splash.
  RawKey release;
  release.key = '`';
  release.pressed = false;
  r.app.handleKey(release);
  CHECK(r.app.splashShowing());
}

TEST(ui_app_header_shows_battery) {
  Rig r;
  static Canvas c;
  r.system.s.batteryPercent = 9;
  r.system.s.batteryState = BatteryState::OnBattery;
  r.app.tick(r.now += 200);
  r.app.draw(c);
  // A low battery: red fill inside the icon at the right edge of the header.
  bool red = false;
  for (int x = 200; x < Canvas::kWidth; ++x) {
    for (int y = 0; y < kHeaderHeight; ++y) red |= c.at(x, y) == kBad;
  }
  CHECK(red);
  r.system.s.batteryPercent = -1;
  r.system.s.batteryState = BatteryState::Unknown;
  r.app.tick(r.now += 200);
  r.app.draw(c);
  // Unknown: no icon, and USB takes the right edge.
  red = false;
  for (int x = 200; x < Canvas::kWidth; ++x) {
    for (int y = 0; y < kHeaderHeight; ++y) red |= c.at(x, y) == kBad;
  }
  CHECK(!red);
}

TEST(ui_battery_percent) {
  CHECK_EQ(batteryPercent(0), -1);
  CHECK_EQ(batteryPercent(3000), 0);
  CHECK_EQ(batteryPercent(3300), 0);
  CHECK_EQ(batteryPercent(3750), 41);
  CHECK_EQ(batteryPercent(4150), 100);
  CHECK_EQ(batteryPercent(4400), 100);  // charging
  // Never goes down as the voltage goes up.
  int last = 0;
  for (int mv = 3200; mv <= 4300; mv += 5) {
    const int p = batteryPercent(mv);
    CHECK(p >= last);
    last = p;
  }
  CHECK(batteryColor(10) == kBad);
  CHECK(batteryColor(30) == kWarn);
  CHECK(batteryColor(80) == kGood);
}

TEST(ui_list_shows_trailing_info_rows) {
  static Canvas c;
  ListRow rows[12];
  rows[10].info = true;
  rows[11].info = true;
  int scroll = 0;
  // 6 rows fit; the last selectable row is 9, and the two info rows after it show too.
  drawList(c, {0, 0, 200, 6 * kListRowHeight}, rows, 12, 9, scroll);
  CHECK_EQ(scroll, 6);
  drawList(c, {0, 0, 200, 6 * kListRowHeight}, rows, 12, 3, scroll);
  CHECK_EQ(scroll, 3);
}

TEST(ui_battery_monitor_smooths) {
  BatteryMonitor m;
  CHECK_EQ(m.percent(), -1);
  m.update(3800, false);
  CHECK_EQ(m.millivolts(), 3800);
  m.update(3820, false);  // noise moves it a quarter of the way
  CHECK_EQ(m.millivolts(), 3805);
  CHECK(!m.charging());
  m.update(0, false);  // the reading failed
  CHECK_EQ(m.percent(), -1);
}

TEST(ui_battery_monitor_charger_steps) {
  BatteryMonitor m;
  m.update(3800, false);
  // One reading past the threshold could be noise: nothing changes yet.
  m.update(3880, false);
  CHECK(!m.charging());
  CHECK_EQ(m.millivolts(), 3800);
  m.update(3880, false);
  CHECK(m.charging());
  CHECK_EQ(m.millivolts(), 3880);
  // Unplugged: the voltage drops back.
  m.update(3805, false);
  m.update(3805, false);
  CHECK(!m.charging());
  CHECK_EQ(m.percent(), batteryPercent(3805));
}

TEST(ui_app_header_charging_hides_percent) {
  Rig r;
  static Canvas c;
  r.system.s.batteryPercent = 97;
  r.app.tick(r.now += 200);
  r.app.draw(c);
  auto count = [&](uint8_t color, int x0, int x1) {
    int n = 0;
    for (int x = x0; x < x1; ++x) {
      for (int y = 0; y < kHeaderHeight; ++y) n += c.at(x, y) == color;
    }
    return n;
  };
  CHECK(count(kText, 190, 219) > 0);  // "97%"
  CHECK_EQ(count(kWarn, 219, Canvas::kWidth), 0);
  r.system.s.batteryState = BatteryState::Charging;
  r.app.tick(r.now += 200);
  r.app.draw(c);
  CHECK_EQ(count(kText, 190, 219), 0);       // no number
  CHECK(count(kWarn, 219, Canvas::kWidth) > 0);  // the bolt, inside the icon
  CHECK_EQ(count(kGood, 219, Canvas::kWidth), 0);  // and no fill
  r.system.s.batteryState = BatteryState::SwitchedOff;
  r.app.tick(r.now += 200);
  r.app.draw(c);
  CHECK_EQ(count(kText, 190, 219), 0);
  CHECK(count(kInfo, 219, Canvas::kWidth) > 0);  // the plug
  CHECK_EQ(count(kWarn, 219, Canvas::kWidth), 0);
  CHECK_EQ(count(kGood, 219, Canvas::kWidth), 0);
}

TEST(ui_battery_monitor_switched_off) {
  BatteryMonitor m;
  // Started on USB with the switch off: USB's voltage through a diode, straight away.
  m.update(4620, false);
  CHECK(m.state() == BatteryState::SwitchedOff);
  // Even a computer on USB doesn't make it charge with the battery disconnected.
  m.update(4615, true);
  CHECK(m.state() == BatteryState::SwitchedOff);
  CHECK_EQ(m.millivolts(), 4615);
  // Switched on while plugged in: down to the battery's level, and charging. One reading
  // isn't enough.
  m.update(3950, false);
  CHECK(m.state() == BatteryState::SwitchedOff);
  m.update(3950, false);
  CHECK(m.state() == BatteryState::Charging);
  CHECK_EQ(m.millivolts(), 3950);
  // Unplugged: the charger's lift goes, and it's on the battery.
  m.update(3880, false);
  m.update(3880, false);
  CHECK(m.state() == BatteryState::OnBattery);
}

TEST(ui_battery_monitor_switch_turned_off_on_usb) {
  BatteryMonitor m;
  m.update(4000, true);
  CHECK(m.state() == BatteryState::Charging);
  m.update(4600, true);
  m.update(4600, true);
  CHECK(m.state() == BatteryState::SwitchedOff);
}

TEST(ui_battery_monitor_full_cell_isnt_switched_off) {
  BatteryMonitor m;
  // A full cell at the end of charging stays under the switched-off level.
  for (int mv = 4100; mv <= 4250; mv += 10) m.update(mv, true);
  CHECK(m.state() == BatteryState::Charging);
  BatteryMonitor fresh;
  fresh.update(4190, false);
  CHECK(fresh.state() == BatteryState::OnBattery);
}

TEST(ui_battery_monitor_ignores_lone_spikes) {
  BatteryMonitor m;
  m.update(3800, false);
  for (int i = 0; i < 10; ++i) {
    m.update(i % 2 ? 3880 : 3720, false);  // alternating, never twice the same way
    CHECK(!m.charging());
  }
  CHECK_EQ(m.millivolts(), 3800);
}

TEST(ui_battery_monitor_usb_power) {
  BatteryMonitor m;
  m.update(4000, true);
  CHECK(m.charging());
  m.update(4000, false);
  CHECK(!m.charging());
  // A drop while not charging isn't an unplug.
  m.update(3900, false);
  m.update(3900, false);
  CHECK(!m.charging());
  CHECK_EQ(m.millivolts(), 3900);
}

TEST(ui_app_confirm_defaults_to_no) {
  Rig r;
  r.keys("fn+b enter");
  CHECK(!r.system.flasherRequested);
  CHECK_EQ(r.app.stackDepth(), 0);
  r.keys("fn+b right enter");
  CHECK(r.system.flasherRequested);
}

TEST(ui_app_dialog_swallows_page_keys) {
  Rig r;
  r.keys("fn+b tab");
  CHECK_EQ(r.app.page(), 0);
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK(!r.system.flasherRequested);
}

TEST(ui_app_mode_menu_restarts_into_other_mode) {
  Rig r;
  r.keys("fn+` down enter y");
  CHECK_EQ(r.system.requestedMode, static_cast<int>(Mode::Sequencer));
}

TEST(ui_app_mode_menu_current_mode_just_closes) {
  Rig r;
  r.keys("fn+` enter");
  CHECK_EQ(r.system.requestedMode, -1);
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(ui_app_mode_menu_has_no_other_firmware_row_on_its_own) {
  Rig r;
  // Down past LFO stays on LFO.
  r.keys("fn+` down down down down enter y");
  CHECK_EQ(r.system.requestedMode, static_cast<int>(Mode::Lfo));
  CHECK_EQ(r.system.switchRequests, 0);
}

TEST(ui_app_mode_menu_restarts_into_other_firmware) {
  Rig r;
  r.system.hasOther = true;
  r.keys("fn+` down down down enter");
  CHECK_EQ(r.app.stackDepth(), 2);  // the menu, and the question over it
  r.keys("n");
  CHECK_EQ(r.system.switchRequests, 0);
  r.keys("enter y");
  CHECK_EQ(r.system.switchRequests, 1);
  CHECK_EQ(r.system.requestedMode, -1);
}

TEST(ui_app_mode_menu_says_when_other_firmware_cant_start) {
  Rig r;
  r.system.hasOther = true;
  r.system.switchWorks = false;
  r.keys("fn+` down down down enter y");
  CHECK_EQ(r.system.switchRequests, 1);
  // Still on the menu, with a toast over it.
  CHECK_EQ(r.app.stackDepth(), 1);
  Canvas canvas;
  r.app.draw(canvas);
  CHECK(canvas.at(Canvas::kWidth / 2, Canvas::kHeight - 22) == kAccent);
}

TEST(ui_app_mode_menu_fits_four_rows) {
  Rig r;
  r.system.hasOther = true;
  r.keys("fn+` down down down");
  Canvas canvas;
  r.app.draw(canvas);
  // The fourth row, selected, ends above the bottom edge with the screen's black under it.
  const int top = kBodyTop + 2 + 3 * 28;
  CHECK(canvas.at(kMargin + 1, top + 1) == kAccent);
  CHECK(canvas.at(kMargin + 20, top + 24) == kPanelHi);
  CHECK(top + 26 < Canvas::kHeight);
  CHECK(canvas.at(kMargin + 20, Canvas::kHeight - 1) != kPanelHi);
}

TEST(ui_app_no_modes_fn_backtick_offers_other_firmware) {
  FakeSystem system;
  App app{system, {"WS", false, false}};
  PlaceholderScreen page{"Cards", "Cards", ""};
  app.addPage(&page);
  app.tick(1000);
  for (const RawKey& k : parseKeys("fn+`")) app.handleKey(k);
  CHECK_EQ(app.stackDepth(), 0);  // only the one firmware: nothing to offer
  system.hasOther = true;
  for (const RawKey& k : parseKeys("fn+` enter")) app.handleKey(k);
  CHECK_EQ(system.switchRequests, 0);  // No is the default
  CHECK_EQ(app.stackDepth(), 0);
  for (const RawKey& k : parseKeys("fn+` y")) app.handleKey(k);
  CHECK_EQ(system.switchRequests, 1);
}

TEST(ui_app_back_pops_pushed_screen) {
  Rig r;
  r.keys("tab down down down down enter");  // Diagnostics
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(std::strcmp(r.app.top()->title(), "Diagnostics") == 0);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.app.page(), 1);
}

TEST(ui_app_fn_h_shows_manual) {
  Rig r;
  r.keys("fn+h");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(std::strcmp(r.app.top()->title(), "Manual") == 0);
  r.keys("fn+h");  // once is enough
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.keys("fn+h back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(ui_manual_draws_its_qr_code) {
  // Each firmware's code, module for module, with light around it.
  const struct {
    Manual manual;
    const uint8_t* qr;
  } cases[] = {{Manual::BayMud, manual_qr::kBayMud},
               {Manual::Workshop, manual_qr::kWorkshop},
               {Manual::Sistra, manual_qr::kSistra}};
  for (const auto& c : cases) {
    FakeSystem system;
    AppOptions options;
    options.manual = c.manual;
    App app{system, options};
    PlaceholderScreen page{"Page", "Page", ""};
    app.addPage(&page);
    app.tick(1000);
    for (const RawKey& k : parseKeys("fn+h")) app.handleKey(k);
    Canvas canvas;
    app.draw(canvas);
    // Find the code's top-left module: the first dark pixel inside the white box.
    int x0 = -1, y0 = -1;
    for (int y = kBodyTop; y < Canvas::kHeight && x0 < 0; ++y) {
      for (int x = 1; x < Canvas::kWidth / 2; ++x) {
        if (canvas.at(x, y) == kBlack && canvas.at(x - 1, y) == kWhite) {
          x0 = x;
          y0 = y;
          break;
        }
      }
    }
    CHECK(x0 > 0);
    const int scale = 3;
    CHECK(canvas.at(x0 - 2 * scale, y0 - 2 * scale) == kWhite);
    int wrong = 0;
    for (int r = 0; r < manual_qr::kSize; ++r) {
      for (int col = 0; col < manual_qr::kSize; ++col) {
        const bool dark = c.qr[r * manual_qr::kRowBytes + col / 8] & (0x80 >> (col % 8));
        const uint8_t px = canvas.at(x0 + col * scale + 1, y0 + r * scale + 1);
        if (px != (dark ? kBlack : kWhite)) ++wrong;
      }
    }
    CHECK_EQ(wrong, 0);
  }
}

// ---- System page ----

TEST(ui_system_volume_steps) {
  Rig r;
  r.keys("tab down inc");
  CHECK_EQ(r.system.vol, kVolumeUnity + 2);
  r.keys("bdec");
  CHECK_EQ(r.system.vol, kVolumeUnity + 2 - 12);
  r.keys("left");
  CHECK_EQ(r.system.vol, kVolumeUnity - 12);
}

TEST(ui_system_volume_clamps) {
  Rig r;
  r.system.vol = 250;
  r.keys("tab down binc");
  CHECK_EQ(r.system.vol, 255);
  r.system.vol = 3;
  r.keys("bdec");
  CHECK_EQ(r.system.vol, 0);
}

TEST(ui_system_brightness_never_dark) {
  Rig r;
  r.system.bright = 10;
  r.keys("tab down down bdec");
  CHECK_EQ(r.system.bright, kMinBrightness);
  r.keys("binc binc binc binc binc");
  CHECK_EQ(r.system.bright, 100);
}

TEST(ui_system_usb_role_needs_confirm) {
  Rig r;
  r.keys("tab enter");
  CHECK_EQ(r.system.requestedRole, -1);
  r.keys("y");
  CHECK_EQ(r.system.requestedRole, static_cast<int>(UsbRole::Host));
}

TEST(ui_system_usb_role_back_to_device) {
  Rig r;
  r.system.useHost(true, true);
  r.app.tick(r.now += 200);
  r.keys("tab enter y");
  CHECK_EQ(r.system.requestedRole, static_cast<int>(UsbRole::Device));
}

TEST(ui_system_info_rows_are_skipped) {
  Rig r;
  // Role, then the two USB info rows are skipped to reach Volume.
  r.keys("tab down inc");
  CHECK_EQ(r.system.vol, kVolumeUnity + 2);
}

TEST(ui_system_sd_test) {
  Rig r;
  r.keys("tab down down down enter");
  CHECK_EQ(r.system.sdTests, 1);
}

TEST(ui_format_volume) {
  char text[16];
  formatVolume(kVolumeUnity, text, sizeof(text));
  CHECK(std::strcmp(text, "+0.0 dB") == 0);
  formatVolume(kVolumeUnity - 13, text, sizeof(text));
  CHECK(std::strcmp(text, "-6.5 dB") == 0);
  formatVolume(0xFF, text, sizeof(text));
  CHECK(std::strcmp(text, "+32.0 dB") == 0);
  formatVolume(0, text, sizeof(text));
  CHECK(std::strcmp(text, "mute") == 0);
}

TEST(ui_settings_startup_sound) {
  Settings in;
  in.startupSound = false;
  uint8_t blob[kSettingsBlobSize];
  encodeSettings(in, blob, sizeof(blob));
  Settings out;
  CHECK(decodeSettings(blob, sizeof(blob), out));
  CHECK(!out.startupSound);
  // A blob saved before the setting existed had 0 in that byte: the sound plays.
  blob[7] = 0;
  CHECK(decodeSettings(blob, sizeof(blob), out));
  CHECK(out.startupSound);
  const uint8_t older[7] = {'B', 'M', 1, 0, 0, kVolumeUnity, 50};
  CHECK(decodeSettings(older, sizeof(older), out));
  CHECK(out.startupSound);
}

TEST(ui_system_startup_sound_toggles) {
  Rig r;
  // Past Diagnostics and Flash mode to Startup sound.
  r.keys("tab down down down down down down enter");
  CHECK(!r.system.sound);
  r.keys("inc");
  CHECK(r.system.sound);
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(ui_settings_wait_for_key) {
  Settings in;
  CHECK(in.waitForKey);
  in.waitForKey = false;
  uint8_t blob[kSettingsBlobSize];
  encodeSettings(in, blob, sizeof(blob));
  Settings out;
  CHECK(decodeSettings(blob, sizeof(blob), out));
  CHECK(!out.waitForKey);
  // A blob from before the setting existed: on.
  CHECK(decodeSettings(blob, 8, out));
  CHECK(out.waitForKey);
}

TEST(ui_system_wait_for_key_toggles) {
  Rig r;
  r.keys("tab down down down down down down down enter");
  CHECK(!r.system.waitKey);
  CHECK(r.system.sound);
  r.keys("dec");
  CHECK(r.system.waitKey);
}

TEST(synth_sting_renders_and_ends) {
  static synth::StartupSting sting;
  sting.prepare(32000.0f);
  float block[synth::kBlockSize];
  int blocks = 0;
  float peak = 0.0f;
  while (sting.render(block) && blocks < 10000) {
    for (float s : block) peak = std::max(peak, std::fabs(s));
    ++blocks;
  }
  const int expected = static_cast<int>(synth::StartupSting::kSeconds * 32000.0f) / synth::kBlockSize;
  CHECK(blocks >= expected - 1 && blocks <= expected + 1);
  CHECK(peak > 0.2f);
  CHECK(peak < 1.0f);
  CHECK(!sting.render(block));
}

TEST(ui_settings_cc_rate) {
  Settings in;
  CHECK(!in.fastCc);
  in.fastCc = true;
  uint8_t blob[kSettingsBlobSize];
  encodeSettings(in, blob, sizeof(blob));
  Settings out;
  CHECK(decodeSettings(blob, sizeof(blob), out));
  CHECK(out.fastCc);
  // A blob from before the setting existed: Normal, with the rest kept.
  CHECK(decodeSettings(blob, 9, out));
  CHECK(!out.fastCc);
  CHECK(out.waitForKey);
}

TEST(ui_system_cc_rate_toggles) {
  Rig r;
  r.keys("tab down down down down down down down down enter");
  CHECK(r.system.ccFast);
  CHECK(r.system.waitKey);
  r.keys("dec");
  CHECK(!r.system.ccFast);
}
