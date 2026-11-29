#pragma once
#include <cstdint>

#include "seq/project.h"
#include "ui/widgets.h"

// The rows that set where a CC modulator's movement comes from: its source, then the LFO's,
// envelope's or motion's own settings. LFO mode's Edit page and the Sequencer's track
// modulators both use them, so the two can't drift apart.
namespace ui {

enum SourceRow {
  kRowSource = 100,  // above any screen's own row ids
  kRowShape,
  kRowPeriod,
  kRowPhase,
  kRowRetrigger,
  kRowTrigger,
  kRowOneShot,
  kRowAttack,
  kRowDecay,
  kRowSustain,
  kRowRelease,
  kRowAxis,
};
// The most rows addSourceSettings adds.
constexpr int kMaxSourceRows = 6;

// "LFO", "ENV", "MOT" or "--", and a colour for it, for compact lists.
const char* sourceTag(seq::ModSource source);
uint8_t sourceColor(seq::ModSource source);

// Each adds its rows from rows[n], with their ids in ids[], and returns the new count.
int addSourceRow(const seq::CcMod& m, ListRow* rows, int* ids, int n);
int addSourceSettings(const seq::CcMod& m, ListRow* rows, int* ids, int n);

// Changes one of those rows. False, changing nothing, when `id` isn't one.
bool changeSourceRow(seq::CcMod& m, int id, int direction, bool big);

}  // namespace ui
