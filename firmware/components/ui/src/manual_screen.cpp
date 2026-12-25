#include "manual_qr.h"
#include "ui/app.h"
#include "ui/screens.h"
#include "ui/theme.h"

namespace ui {
namespace {

struct ManualInfo {
  const char* name;
  const char* path;
  const uint8_t* qr;
};

const ManualInfo& infoFor(Manual manual) {
  static constexpr ManualInfo kInfo[] = {
      {"Bay Mud", manual_qr::kBayMudPath, manual_qr::kBayMud},
      {"Workshop", manual_qr::kWorkshopPath, manual_qr::kWorkshop},
      {"Sistra", manual_qr::kSistraPath, manual_qr::kSistra},
      {"Clackputer", manual_qr::kClackputerPath, manual_qr::kClackputer},
  };
  return kInfo[static_cast<int>(manual)];
}

// Three pixels a module fills the body's height. The standard asks for four modules of
// light around a code; on a dark screen two are plenty for a phone, and four wouldn't fit.
constexpr int kScale = 3;
constexpr int kQuiet = 2;
constexpr int kBox = (manual_qr::kSize + 2 * kQuiet) * kScale;

bool dark(const uint8_t* qr, int row, int col) {
  return (qr[row * manual_qr::kRowBytes + col / 8] & (0x80 >> (col % 8))) != 0;
}

}  // namespace

bool ManualScreen::onKey(const KeyAction& key, App& app) {
  if (key.action != Action::Enter) return false;
  app.pop();
  return true;
}

void ManualScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  const ManualInfo& info = infoFor(manual_);

  const Rect box{kMargin, body.y + (body.h - kBox) / 2, kBox, kBox};
  canvas.fillRect(box, kWhite);
  const int x0 = box.x + kQuiet * kScale;
  const int y0 = box.y + kQuiet * kScale;
  for (int r = 0; r < manual_qr::kSize; ++r) {
    for (int c = 0; c < manual_qr::kSize; ++c) {
      if (!dark(info.qr, r, c)) continue;
      canvas.fillRect(x0 + c * kScale, y0 + r * kScale, kScale, kScale, kBlack);
    }
  }

  const int x = box.right() + 8;
  const int w = Canvas::kWidth - kMargin - x;
  int y = box.y + 2;
  // The larger font, for a name that fits in it.
  const bool fits = Canvas::textWidth(info.name, Font::Medium) <= w;
  canvas.text(x, fits ? y : y + 6, info.name, kText, fits ? Font::Medium : Font::Small, w);
  canvas.text(x, y + 18, "manual", kTextDim, Font::Small, w);
  y += 38;
  canvas.text(x, y, "Scan it, or go to", kText, Font::Small, w);
  canvas.text(x, y + 14, "cardputer.", kAccent, Font::Small, w);
  canvas.text(x, y + 24, "philmill.dev", kAccent, Font::Small, w);
  canvas.text(x, y + 34, info.path, kAccent, Font::Small, w);
  canvas.text(x, box.bottom() - 8, "Enter: back", kTextDim, Font::Small, w);
}

}  // namespace ui
