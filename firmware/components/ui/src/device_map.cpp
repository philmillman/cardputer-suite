#include "ui/device_map.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "ui/csv.h"

namespace ui {
namespace {

// Names that make a CC an Action, matched as whole words.
constexpr const char* kActionWords[] = {
    "tap tempo", "save", "erase", "undo", "copy", "retrigger", "bank select", "overdub",
    "stop", "record", "reset", "factory", "write", "exit", "menu", "press",
};

bool equalsIgnoringCase(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b) {
    if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b))) {
      return false;
    }
  }
  return *a == *b;
}

int boundedLength(const char* s, int limit) {
  int n = 0;
  while (n < limit && s[n]) ++n;
  return n;
}

bool isWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }

// True if `word` appears in `text` as whole words, ignoring case.
bool hasWord(const char* text, const char* word) {
  const size_t n = std::strlen(word);
  for (const char* p = text; *p; ++p) {
    if (p != text && isWordChar(p[-1])) continue;
    size_t k = 0;
    while (k < n && p[k] &&
           std::tolower(static_cast<unsigned char>(p[k])) == static_cast<unsigned char>(word[k])) {
      ++k;
    }
    if (k == n && !isWordChar(p[n])) return true;
  }
  return false;
}

bool readNumber(const char* s, int& out) {
  while (*s == ' ') ++s;
  if (!*s) return false;
  int v = 0;
  for (; *s && *s != ' '; ++s) {
    if (*s < '0' || *s > '9') return false;
    v = v * 10 + (*s - '0');
    if (v > 100000) return false;
  }
  while (*s == ' ') ++s;
  if (*s) return false;
  out = v;
  return true;
}

// One "lo-hi: Label" part of a usage column.
struct Segment {
  uint8_t lo;
  uint8_t hi;
  uint16_t length;
  const char* text;
};

// Splits "0-31: Square; 32-63: Ramp" into segments. Returns the count, or -1 when it isn't
// in that shape (free text), which is treated as no labels.
int splitUsage(const char* usage, Segment* out, int capacity) {
  int count = 0;
  const char* p = usage;
  while (*p) {
    while (*p == ' ' || *p == ';') ++p;
    if (!*p) break;
    int lo = 0;
    if (!std::isdigit(static_cast<unsigned char>(*p))) return -1;
    while (std::isdigit(static_cast<unsigned char>(*p))) lo = lo * 10 + (*p++ - '0');
    while (*p == ' ') ++p;
    int hi = lo;
    if (*p == '-' || *p == '~') {
      ++p;
      while (*p == ' ') ++p;
      if (!std::isdigit(static_cast<unsigned char>(*p))) return -1;
      hi = 0;
      while (std::isdigit(static_cast<unsigned char>(*p))) hi = hi * 10 + (*p++ - '0');
      while (*p == ' ') ++p;
    }
    if (*p != ':') return -1;
    ++p;
    while (*p == ' ') ++p;
    const char* text = p;
    while (*p && *p != ';') ++p;
    const char* end = p;
    while (end > text && end[-1] == ' ') --end;
    if (count == capacity) return -1;
    if (lo > 127 || hi > 127) return -1;
    out[count++] = {static_cast<uint8_t>(lo), static_cast<uint8_t>(hi < lo ? lo : hi),
                    static_cast<uint16_t>(end - text), text};
  }
  return count;
}

enum Column {
  kManufacturer,
  kDevice,
  kSection,
  kName,
  kCcMsb,
  kCcMin,
  kCcMax,
  kNotes,
  kUsage,
  kColumnCount
};
constexpr const char* kColumnNames[kColumnCount] = {
    "manufacturer", "device", "section", "parameter_name", "cc_msb",
    "cc_min_value", "cc_max_value", "notes", "usage"};

struct ParseState {
  DeviceMap* map;
  int column[kColumnCount];
  bool header = false;
  int errorLine = 0;
};

const char* field(const ParseState& s, const char* const* fields, int count, Column c) {
  const int i = s.column[c];
  return (i >= 0 && i < count) ? fields[i] : "";
}

bool onRecord(void* context, const char* const* fields, int count, int line) {
  auto& s = *static_cast<ParseState*>(context);
  auto fail = [&]() {
    if (s.errorLine == 0) s.errorLine = line;
    return true;
  };
  if (!s.header) {
    for (int c = 0; c < kColumnCount; ++c) {
      s.column[c] = -1;
      for (int i = 0; i < count; ++i) {
        if (equalsIgnoringCase(fields[i], kColumnNames[c])) s.column[c] = i;
      }
    }
    s.header = s.column[kCcMsb] >= 0 && s.column[kName] >= 0;
    return s.header;  // not a chart: stop
  }
  DeviceMap& map = *s.map;
  if (!map.device()[0]) {
    map.setDevice(field(s, fields, count, kManufacturer), field(s, fields, count, kDevice));
  }
  int cc = 0;
  const char* msb = field(s, fields, count, kCcMsb);
  bool empty = true;
  for (const char* p = msb; *p; ++p) empty &= *p == ' ';
  if (empty) return true;  // NRPN only
  if (!readNumber(msb, cc) || cc > 127) return fail();
  int lo = 0;
  int hi = 127;
  const char* minText = field(s, fields, count, kCcMin);
  const char* maxText = field(s, fields, count, kCcMax);
  if (*minText && !readNumber(minText, lo)) return fail();
  if (*maxText && !readNumber(maxText, hi)) return fail();
  if (lo > 127) lo = 127;
  if (hi > 127) hi = 127;
  if (hi < lo) hi = lo;

  DeviceCc entry;
  entry.cc = static_cast<uint8_t>(cc);
  entry.min = static_cast<uint8_t>(lo);
  entry.max = static_cast<uint8_t>(hi);
  const char* name = field(s, fields, count, kName);
  const int nameAt = map.addText(name, boundedLength(name, DeviceMap::kNameLength));
  const int section = map.addSection(field(s, fields, count, kSection));
  if (nameAt < 0 || section < 0) return fail();
  entry.name = static_cast<uint16_t>(nameAt);
  entry.section = static_cast<uint8_t>(section);

  Segment segments[24];
  const int n = splitUsage(field(s, fields, count, kUsage), segments, 24);
  if (n <= 0) {
    entry.kind = CcKind::Continuous;
  } else if (n == 1 && segments[0].lo <= lo && segments[0].hi >= hi) {
    entry.kind = CcKind::Action;  // every value does the one thing
  } else if (n == 2) {
    entry.kind = CcKind::Switch;
  } else {
    entry.kind = CcKind::Stepped;
  }
  for (const char* word : kActionWords) {
    if (hasWord(name, word)) entry.kind = CcKind::Action;
  }
  // 120-127 are channel mode messages (all sound off, local control, all notes off...).
  if (cc >= 120) entry.kind = CcKind::Action;
  // Global settings are written to the device's memory every time they change.
  if (hasWord(field(s, fields, count, kNotes), "saved globally")) entry.kind = CcKind::Action;

  entry.firstLabel = static_cast<uint16_t>(map.labelCount());
  for (int k = 0; k < n; ++k) {
    const int text = map.addText(segments[k].text, segments[k].length);
    if (text < 0 || !map.addLabel(static_cast<uint8_t>(segments[k].lo),
                                  static_cast<uint8_t>(segments[k].hi), text)) {
      fail();
      break;
    }
    ++entry.labelCount;
  }
  if (!map.addCc(entry)) return fail();
  return true;
}

}  // namespace

const char* ccKindTag(CcKind kind) {
  switch (kind) {
    case CcKind::Stepped: return "step";
    case CcKind::Switch: return "sw";
    case CcKind::Action: return "act";
    default: return "";
  }
}

void DeviceMap::clear() {
  device_[0] = '\0';
  count_ = 0;
  labelCount_ = 0;
  sectionCount_ = 0;
  poolUsed_ = 0;
}

void DeviceMap::setDevice(const char* manufacturer, const char* device) {
  std::snprintf(device_, sizeof(device_), "%.*s%s%.*s", kNameLength, manufacturer,
                *manufacturer && *device ? " " : "", kNameLength, device);
}

const DeviceCc* DeviceMap::find(uint8_t cc) const {
  for (int i = 0; i < count_; ++i) {
    if (ccs_[i].cc == cc) return &ccs_[i];
  }
  return nullptr;
}

const DeviceCc* DeviceMap::findByName(const char* name) const {
  for (int i = 0; i < count_; ++i) {
    if (equalsIgnoringCase(pool_ + ccs_[i].name, name)) return &ccs_[i];
  }
  return nullptr;
}

const char* DeviceMap::label(const DeviceCc& cc, int value) const {
  for (int i = 0; i < cc.labelCount; ++i) {
    const Label& l = labels_[cc.firstLabel + i];
    if (value >= l.lo && value <= l.hi) return pool_ + l.text;
  }
  return nullptr;
}

bool DeviceMap::blocks(uint8_t cc) const {
  for (int i = 0; i < count_; ++i) {
    if (ccs_[i].cc == cc && ccs_[i].kind == CcKind::Action) return true;
  }
  return false;
}

int DeviceMap::nextCc(int current, int direction) const {
  int best = -1;
  for (int i = 0; i < count_; ++i) {
    const int n = ccs_[i].cc;
    if (blocks(static_cast<uint8_t>(n))) continue;
    if (direction > 0 ? n <= current : n >= current) continue;
    if (best < 0 || (direction > 0 ? n < best : n > best)) best = n;
  }
  return best < 0 ? current : best;
}

bool DeviceMap::addCc(const DeviceCc& cc) {
  if (count_ == kMaxCcs) return false;
  ccs_[count_++] = cc;
  return true;
}

int DeviceMap::addText(const char* text, int length) {
  if (poolUsed_ + length + 1 > kPoolSize) return -1;
  const int at = poolUsed_;
  std::memcpy(pool_ + at, text, static_cast<size_t>(length));
  pool_[at + length] = '\0';
  poolUsed_ += length + 1;
  return at;
}

int DeviceMap::addSection(const char* text) {
  for (int i = 0; i < sectionCount_; ++i) {
    if (std::strcmp(pool_ + sections_[i], text) == 0) return i;
  }
  if (sectionCount_ == kMaxSections) return -1;
  const int at = addText(text, boundedLength(text, kNameLength));
  if (at < 0) return -1;
  sections_[sectionCount_] = static_cast<uint16_t>(at);
  return sectionCount_++;
}

bool DeviceMap::addLabel(uint8_t lo, uint8_t hi, int text) {
  if (labelCount_ == kMaxLabels) return false;
  labels_[labelCount_++] = {lo, hi, static_cast<uint16_t>(text)};
  return true;
}

bool parseDeviceCsv(const char* text, int length, DeviceMap& out, int* errorLine) {
  out.clear();
  ParseState state;
  state.map = &out;
  const int records = readCsv(text, length, onRecord, &state);
  if (records < 0 && state.errorLine == 0) state.errorLine = 1;
  if (errorLine) *errorLine = state.errorLine;
  return state.header && out.count() > 0;
}

}  // namespace ui
