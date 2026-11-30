#pragma once

namespace ui {

// Each firmware's own version: what its System page's Firmware row shows. Each version has
// a section in the site's changelog, web/src/changes/index.html, whose id is the firmware's
// release name and the version (#workshop-cardputer-v0.4.0); a desktop test checks each
// firmware's newest section is its version. web/build.py, host/tools/make_manual.py and the
// Release workflow read them from here too. A new build of one firmware changes its line
// here and adds its section at the top of the changelog.
//
// Up to 0.3.0 the three shared one version, and those sections' ids are the version alone
// (#v0.3.0). Such a section is the newest of each firmware still on that version.
constexpr const char* kBayMudVersion = "0.3.0";     // bay-mud
constexpr const char* kWorkshopVersion = "0.3.0";   // workshop-cardputer
constexpr const char* kSistraVersion = "0.3.0";     // sistra-cardputer

}  // namespace ui
