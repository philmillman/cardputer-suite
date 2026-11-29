#pragma once

namespace ui {

// The version of all three firmwares, built together: what the System page's Firmware row
// shows. Each one has a section in the site's changelog, web/src/changes/index.html, with
// the id "v" and the version (#v0.3.0); a desktop test checks the newest is this one.
// web/build.py and host/tools/make_manual.py read it from here too, for the flasher and the
// manuals. A new build changes it here and adds its section at the top of the changelog.
constexpr const char* kSuiteVersion = "0.3.0";

}  // namespace ui
