#pragma once
#include <cstdint>

namespace ui {

// What a CC does to a device, from its chart.
//   Continuous: a smooth range, the thing to aim an LFO at.
//   Stepped:    a few modes across the range ("0-31: Square; 32-63: Ramp; ...").
//   Switch:     two states.
//   Action:     a one-shot or a setting that shouldn't be swept: save, erase, tap tempo,
//               factory reset, anything saved globally, and the channel mode messages
//               (CC 120-127). LFO slots never send these.
enum class CcKind : uint8_t { Continuous, Stepped, Switch, Action };

// "step", "sw", "act", or "" for Continuous.
const char* ccKindTag(CcKind kind);

struct DeviceCc {
  uint8_t cc = 0;
  uint8_t min = 0;
  uint8_t max = 127;
  uint8_t section = 0;
  CcKind kind = CcKind::Continuous;
  uint16_t name = 0;  // offsets into the map's text pool
  uint16_t firstLabel = 0;
  uint8_t labelCount = 0;
};

// One device's CC chart, read from a pencilresearch/midi CSV:
//   manufacturer,device,section,parameter_name,parameter_description,cc_msb,cc_lsb,
//   cc_min_value,cc_max_value,cc_default_value,nrpn_msb,...,orientation,notes,usage
// Columns are found by their header names, so new columns don't matter. Rows with no CC
// (NRPN only) are skipped, and 14-bit pairs use their MSB.
class DeviceMap {
 public:
  static constexpr int kMaxCcs = 160;
  static constexpr int kMaxLabels = 256;
  static constexpr int kMaxSections = 40;
  static constexpr int kPoolSize = 6144;
  static constexpr int kNameLength = 31;

  void clear();
  const char* device() const { return device_; }  // "Hologram Microcosm"
  int count() const { return count_; }
  const DeviceCc& at(int index) const { return ccs_[index]; }
  const char* name(const DeviceCc& cc) const { return pool_ + cc.name; }
  int sectionCount() const { return sectionCount_; }
  const char* sectionName(int section) const { return pool_ + sections_[section]; }
  // The first entry for a CC number, or nullptr.
  const DeviceCc* find(uint8_t cc) const;
  // An entry by name, ignoring case, or nullptr.
  const DeviceCc* findByName(const char* name) const;
  // The label for a value, e.g. "Large hall", or nullptr when the chart has none.
  const char* label(const DeviceCc& cc, int value) const;
  // True when any entry for this number is an Action, so it must never be sent.
  bool blocks(uint8_t cc) const;
  // The next CC number in the chart, in number order, that isn't an Action. Past either end
  // it stays put. From a number not in the chart it goes to the nearest one that way.
  int nextCc(int current, int direction) const;

  // Used by the parser.
  bool addCc(const DeviceCc& cc);
  int addText(const char* text, int length);  // -1 when the pool is full
  int addSection(const char* text);           // reuses a section with the same name
  bool addLabel(uint8_t lo, uint8_t hi, int text);
  int labelCount() const { return labelCount_; }
  void setDevice(const char* manufacturer, const char* device);

 private:
  struct Label {
    uint8_t lo;
    uint8_t hi;
    uint16_t text;
  };
  char device_[kNameLength * 2 + 2] = "";
  DeviceCc ccs_[kMaxCcs];
  int count_ = 0;
  Label labels_[kMaxLabels];
  int labelCount_ = 0;
  uint16_t sections_[kMaxSections];
  int sectionCount_ = 0;
  char pool_[kPoolSize];
  int poolUsed_ = 0;
};

// Fills `out` from a CSV chart. Returns false when it has no header or no CCs. A row that
// can't be used (a bad number, or a full map) sets `errorLine` to its line, from 1, and is
// skipped.
bool parseDeviceCsv(const char* text, int length, DeviceMap& out, int* errorLine = nullptr);

}  // namespace ui
