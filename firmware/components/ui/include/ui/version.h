#pragma once

namespace ui {

// Each firmware's own version: what its System page's Firmware row shows. Each version has
// a section in the site's changelog, web/src/changes/index.html, whose id is the firmware's
// release name and the version (#workshop-cardputer-v0.4.0); a desktop test checks each
// firmware's newest section is its version. web/build.py, host/tools/make_manual.py and the
// Release workflow read them from here too. A new build of one firmware changes its line
// here and adds its section at the top of the changelog. Up to 0.3.0 the three were
// numbered together, and each has a section for each of those versions it was built in.
constexpr const char* kBayMudVersion = "0.5.0";     // bay-mud
constexpr const char* kWorkshopVersion = "0.6.0";   // workshop-cardputer
constexpr const char* kSistraVersion = "0.3.1";     // sistra-cardputer
constexpr const char* kClackputerVersion = "0.1.0";  // clackputer

}  // namespace ui
