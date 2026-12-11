#include "cards/catalog.h"

#include <strings.h>

#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <new>

#include "cards/json_stream.h"

namespace cards {

namespace {

// ---- foldToAscii -------------------------------------------------------------------------

// The base letters of U+00C0..U+00FF and U+0100..U+017F.
const char* const kLatin1[64] = {
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
    "D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "TH", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "th", "y",
};
const char* const kLatinA[128] = {
    "A", "a", "A", "a", "A", "a", "C", "c", "C", "c", "C", "c", "C", "c", "D", "d",
    "D", "d", "E", "e", "E", "e", "E", "e", "E", "e", "E", "e", "G", "g", "G", "g",
    "G", "g", "G", "g", "H", "h", "H", "h", "I", "i", "I", "i", "I", "i", "I", "i",
    "I", "i", "IJ", "ij", "J", "j", "K", "k", "k", "L", "l", "L", "l", "L", "l", "L",
    "l", "L", "l", "N", "n", "N", "n", "N", "n", "'n", "N", "n", "O", "o", "O", "o",
    "O", "o", "OE", "oe", "R", "r", "R", "r", "R", "r", "S", "s", "S", "s", "S", "s",
    "S", "s", "T", "t", "T", "t", "T", "t", "U", "u", "U", "u", "U", "u", "U", "u",
    "U", "u", "U", "u", "W", "w", "Y", "y", "Y", "Z", "z", "Z", "z", "Z", "z", "s",
};

// What a code point is written as: a string (possibly empty, to drop it), or null for '?'.
const char* mapCodePoint(uint32_t c) {
  if (c >= 0xC0 && c <= 0xFF) return kLatin1[c - 0xC0];
  if (c >= 0x100 && c <= 0x17F) return kLatinA[c - 0x100];
  switch (c) {
    case 0xA0: return " ";
    case 0xA9: return "(c)";
    case 0xAB: case 0xBB: return "\"";
    case 0xAD: return "";  // soft hyphen
    case 0xAE: return "(R)";
    case 0xB0: return "deg";
    case 0xB1: return "+/-";
    case 0xB2: return "2";
    case 0xB3: return "3";
    case 0xB5: return "u";
    case 0xB7: return "*";
    case 0xB9: return "1";
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015:
    case 0x2212:
      return "-";
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032: case 0x2039:
    case 0x203A:
      return "'";
    case 0x201C: case 0x201D: case 0x201E: case 0x201F: case 0x2033:
      return "\"";
    case 0x2022: case 0x2023: case 0x2027: case 0x2219: case 0x22C5: case 0x25E6:
      return "*";
    case 0x2026: return "...";
    case 0x2122: return "(tm)";
    case 0x2190: return "<-";
    case 0x2192: return "->";
    case 0x2194: return "<->";
    case 0x21D0: return "<=";
    case 0x21D2: return "=>";
    case 0x2248: return "~";
    case 0x2260: return "!=";
    case 0x2264: return "<=";
    case 0x2265: return ">=";
    case 0xFB01: return "fi";
    case 0xFB02: return "fl";
    case 0x200B: case 0x200C: case 0x200D: case 0x2060: case 0xFEFF:
      return "";  // zero width
    default: break;
  }
  // Every other kind of space.
  if ((c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000 ||
      c == 0x1680 || c == 0x2028 || c == 0x2029) {
    return " ";
  }
  return nullptr;
}

// Reads one code point from `s` (`n` bytes left). Returns how many bytes it took; a bad
// sequence comes back as 0xFFFFFFFF, its length one code point's worth.
int decodeUtf8(const unsigned char* s, int n, uint32_t& code) {
  const unsigned char b = s[0];
  if (b < 0x80) {
    code = b;
    return 1;
  }
  int length;
  uint32_t value;
  uint32_t least;
  if (b >= 0xC2 && b <= 0xDF) {
    length = 2, value = b & 0x1Fu, least = 0x80;
  } else if (b >= 0xE0 && b <= 0xEF) {
    length = 3, value = b & 0x0Fu, least = 0x800;
  } else if (b >= 0xF0 && b <= 0xF4) {
    length = 4, value = b & 0x07u, least = 0x10000;
  } else {
    code = 0xFFFFFFFFu;  // a stray continuation byte, or never valid
    return 1;
  }
  int taken = 1;
  while (taken < length && taken < n && (s[taken] & 0xC0) == 0x80) {
    value = (value << 6) | (s[taken] & 0x3Fu);
    ++taken;
  }
  if (taken < length || value < least || value > 0x10FFFF ||
      (value >= 0xD800 && value <= 0xDFFF)) {
    code = 0xFFFFFFFFu;
    return taken;
  }
  code = value;
  return length;
}

// Appends whole pieces to a fixed buffer, stopping at the first that doesn't fit.
class Writer {
 public:
  Writer(char* out, int size) : out_(out), room_(size - 1) {}
  // Writes `breaks` line breaks (or one space) and then `text`, all or nothing.
  bool put(const char* text, int breaks, bool space) {
    const int length = static_cast<int>(std::strlen(text));
    const int lead = breaks > 0 ? breaks * 2 : (space ? 1 : 0);
    if (full_ || length_ + lead + length > room_) {
      full_ = true;
      return false;
    }
    if (breaks > 0) {
      for (int i = 0; i < breaks; ++i) {
        out_[length_++] = '\\';
        out_[length_++] = 'n';
      }
    } else if (space) {
      out_[length_++] = ' ';
    }
    std::memcpy(out_ + length_, text, static_cast<size_t>(length));
    length_ += length;
    return true;
  }
  bool full() const { return full_; }
  bool empty() const { return length_ == 0; }
  void finish() { out_[length_] = '\0'; }

 private:
  char* out_;
  int room_;
  int length_ = 0;
  bool full_ = false;
};

// ---- parsing the index -------------------------------------------------------------------

constexpr int kLineBytes = 1536;

// Reads one line (without its newline) into `buf`. `consumed` is how many bytes of the file
// it took, newline included. A line longer than `cap` - 1 is read to its end and dropped:
// `tooLong` says so. False at the end of the file.
bool readLine(std::FILE* file, char* buf, int cap, int& consumed, bool& tooLong) {
  consumed = 0;
  tooLong = false;
  if (!std::fgets(buf, cap, file)) return false;
  int length = static_cast<int>(std::strlen(buf));
  consumed = length;
  if (length > 0 && buf[length - 1] != '\n' && !std::feof(file)) {
    tooLong = true;
    char scrap[64];
    for (;;) {
      if (!std::fgets(scrap, sizeof(scrap), file)) break;
      const int n = static_cast<int>(std::strlen(scrap));
      consumed += n;
      if (n > 0 && scrap[n - 1] == '\n') break;
    }
    return true;
  }
  while (length > 0 && (buf[length - 1] == '\n' || buf[length - 1] == '\r')) buf[--length] = 0;
  return true;
}

// Splits `line` at tabs, in place. Returns how many fields; `fields` holds up to `max`.
int splitTabs(char* line, char** fields, int max) {
  int count = 0;
  char* p = line;
  for (;;) {
    if (count < max) fields[count] = p;
    ++count;
    char* tab = std::strchr(p, '\t');
    if (!tab) break;
    *tab = '\0';
    p = tab + 1;
  }
  return count < max ? count : max;
}

// The YYYY-MM-DD a date in the catalogue starts with, into `out`, or "-" when it doesn't
// start with one.
void isoDate(const char* in, char out[11]) {
  bool ok = in != nullptr;
  for (int i = 0; ok && i < 10; ++i) {
    const char c = in[i];
    ok = (i == 4 || i == 7) ? c == '-' : (c >= '0' && c <= '9');
  }
  if (ok) {
    std::memcpy(out, in, 10);
    out[10] = '\0';
  } else {
    std::strcpy(out, "-");
  }
}

// A YYYY-MM-DD date as the number YYYYMMDD, so later dates are bigger; 0 for anything else.
uint32_t dateNumber(const char* text) {
  char date[11];
  isoDate(text, date);
  if (date[0] == '-') return 0;
  uint32_t n = 0;
  for (int i = 0; i < 10; ++i) {
    if (date[i] != '-') n = n * 10 + static_cast<uint32_t>(date[i] - '0');
  }
  return n;
}

bool parseNumber(const char* text, uint32_t& value) {
  if (!*text) return false;
  uint64_t v = 0;
  for (const char* p = text; *p; ++p) {
    if (*p < '0' || *p > '9') return false;
    v = v * 10 + static_cast<uint64_t>(*p - '0');
    if (v > 0xFFFFFFFFull) return false;
  }
  value = static_cast<uint32_t>(v);
  return true;
}

bool parseHeader(char* line, uint32_t& bytes) {
  char* f[4];
  if (splitTabs(line, f, 4) != 3) return false;
  uint32_t version;
  return std::strcmp(f[0], kIndexMagic) == 0 && parseNumber(f[1], version) &&
         version == static_cast<uint32_t>(kIndexVersion) && parseNumber(f[2], bytes);
}

// Reads the E line from the tail of the file, which has to be its last line.
bool readTrailer(std::FILE* file, uint32_t& cards) {
  if (std::fseek(file, 0, SEEK_END) != 0) return false;
  const long size = std::ftell(file);
  if (size <= 0) return false;
  const long start = size > 64 ? size - 64 : 0;
  if (std::fseek(file, start, SEEK_SET) != 0) return false;
  char tail[65];
  const size_t got = std::fread(tail, 1, 64, file);
  int length = static_cast<int>(got);
  while (length > 0 && (tail[length - 1] == '\n' || tail[length - 1] == '\r')) --length;
  tail[length] = '\0';
  char* line = tail;
  if (const char* newline = std::strrchr(tail, '\n')) {
    line = tail + (newline - tail) + 1;
  } else if (start > 0) {
    return false;  // the last line is longer than anything the trailer could be
  }
  return line[0] == 'E' && line[1] == '\t' && parseNumber(line + 2, cards);
}

void copyField(char* out, int size, const char* text) {
  std::snprintf(out, static_cast<size_t>(size), "%s", text);
}

// Turns each backslash-n back into a line break.
void unescapeLines(char* out, int size, const char* text) {
  int n = 0;
  for (const char* p = text; *p && n < size - 1; ++p) {
    if (p[0] == '\\' && p[1] == 'n') {
      out[n++] = '\n';
      ++p;
    } else {
      out[n++] = *p;
    }
  }
  out[n] = '\0';
}

bool isHex64(const char* s) {
  for (int i = 0; i < 64; ++i) {
    const char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
      return false;
    }
  }
  return s[64] == '\0';
}

// ---- building the index ------------------------------------------------------------------

// A field's text as it arrives, still UTF-8, with room beyond the length it'll be cut to
// (accents and long dashes fold to less than they take) and a note of when it didn't fit.
struct FieldBase {
  char* data;
  int cap;
  int length = 0;
  bool over = false;
  FieldBase(char* d, int c) : data(d), cap(c) {}
  void clear() {
    length = 0;
    over = false;
  }
  void add(const char* text, int n) {
    for (int i = 0; i < n; ++i) {
      if (length < cap) {
        data[length++] = text[i];
      } else {
        over = true;
        break;
      }
    }
  }
  // Ends the text; a multi-byte character cut in half by the cap is dropped.
  const char* done() {
    if (over) {
      int i = length;
      while (i > 0 && (static_cast<unsigned char>(data[i - 1]) & 0xC0) == 0x80) --i;
      if (i > 0 && static_cast<unsigned char>(data[i - 1]) >= 0xC0) --i;
      length = i;
    }
    data[length] = '\0';
    return data;
  }
};

template <int N>
struct Field : FieldBase {
  char buffer[N + 1];
  Field() : FieldBase(buffer, N) { buffer[0] = '\0'; }
  Field(const Field&) = delete;
  Field& operator=(const Field&) = delete;
};

struct Download {
  Field<80> name;
  Field<kFirmwareUrlLength + 1> url;  // one over, to know when it's too long
  Field<64> sha;
  Field<8> size;
  bool sawSha = false;
  void clear() {
    name.clear();
    url.clear();
    sha.clear();
    size.clear();
  }
};

// One card's worth, held while its object is read. About 4KB, so on the heap.
struct Card {
  Field<48> id;
  Field<80> title;
  Field<8> draft;
  Field<240> shortDescription;
  Field<1400> summary;
  Field<16> status;
  Field<40> version;
  Field<96> creator;
  Field<48> license;
  Field<32> updated;
  Field<8> requires16;
  Field<300> readmeUrl;
  Download downloads[kMaxFirmwares];
  int downloadCount = 0;
  // One knob, jack, LED, switch position or view at a time, as it's read.
  Field<120> itemLabel;
  Field<1400> itemText;  // a description, or a switch position's text
  Field<16> itemType;
  Field<32> itemId;      // an LED's id
  Field<32> viewId;
  Field<64> viewName;
  Field<48> defaultView;
  // The folded text, on its way to the file.
  char scratch[(kCardSummaryLength > kPanelTextLength ? kCardSummaryLength : kPanelTextLength) + 1];

  void clear() {
    id.clear();
    title.clear();
    draft.clear();
    shortDescription.clear();
    summary.clear();
    status.clear();
    version.clear();
    creator.clear();
    license.clear();
    updated.clear();
    requires16.clear();
    readmeUrl.clear();
    downloadCount = 0;
  }
};

// FNV-1a, to tell whether a view's knob says the same as the one it would replace.
uint32_t hashText(uint32_t hash, const char* text) {
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
    hash = (hash ^ *p) * 16777619u;
  }
  return (hash ^ 0xFFu) * 16777619u;  // so "a" + "bc" and "ab" + "c" differ
}

// The letter panels.txt uses for a part of the panel object, or 0.
char sectionLetter(const char* key) {
  if (std::strcmp(key, "controls") == 0) return 'c';
  if (std::strcmp(key, "inputs") == 0) return 'i';
  if (std::strcmp(key, "outputs") == 0) return 'o';
  return 0;
}

class IndexSink : public JsonSink {
 public:
  IndexSink(Card& card, std::FILE* out, std::FILE* panels)
      : card_(card), out_(out), panels_(panels) {}

  void onBegin(JsonType type, int depth, const char* key) override {
    if (depth < kPathDepth) {
      std::snprintf(path_[depth], sizeof(path_[depth]), "%s", key);
      types_[depth] = type;
    }
    target_ = nullptr;
    if (depth == 0) {
      rootIsObject_ = type == JsonType::Object;
    } else if (depth == 1) {
      if (rootIsObject_ && type == JsonType::Array && std::strcmp(key, "cards") == 0) {
        inCards_ = true;
      }
    } else if (depth == 2) {
      if (inCards_ && type == JsonType::Object) {
        inCard_ = true;
        card_.clear();
        startCardPanel();
      }
    } else if (inCard_ && depth < kPathDepth) {
      if (!selectPanel(type, depth, key) && depth <= 5) select(type, depth, key);
    }
  }

  void onText(const char* text, int length) override {
    if (target_) target_->add(text, length);
  }

  void onEnd(JsonType type, int depth) override {
    target_ = nullptr;
    if (inCard_ && depth >= 3 && depth < kPathDepth) endPanel(type, depth);
    if (depth == 1 && type == JsonType::Array && inCards_) {
      inCards_ = false;
      sawCards_ = true;
    } else if (depth == 2 && type == JsonType::Object && inCard_) {
      inCard_ = false;
      writeCard();
    } else if (depth == 4 && type == JsonType::Object && inCard_ && inDownloads()) {
      endDownload();
    }
  }

  bool sawCards() const { return sawCards_; }
  bool writeFailed() const { return writeFailed_; }
  int cards() const { return cards_; }
  int firmwares() const { return firmwares_; }
  int skipped() const { return skipped_; }
  int panels() const { return panels_written_; }
  int readmes() const { return readmes_; }

 private:
  // Deep enough for cards[n].panel_views.items[n].panel.controls.x.label.
  static constexpr int kPathDepth = 10;
  static constexpr int kMaxHashes = 32;

  bool at(int depth, const char* key, JsonType type) const {
    return types_[depth] == type && std::strcmp(path_[depth], key) == 0;
  }

  // ---- the panel ----

  void startCardPanel() {
    cardStart_ = panelsBytes_;
    records_ = 0;
    hashCount_ = 0;
    viewIndex_ = -1;
    itemDepth_ = -1;
    panelText_ = false;
    card_.defaultView.clear();
  }

  // Where the value being begun sits, for what panels.txt wants. True when it was one of
  // those, so select() needn't look.
  bool selectPanel(JsonType type, int depth, const char* key) {
    const bool text = type == JsonType::String;
    const bool object = type == JsonType::Object;
    // Inside a knob, jack or LED: its fields.
    if (itemDepth_ >= 0 && depth == itemDepth_ + 1) {
      if (text && std::strcmp(key, "label") == 0) target_ = &card_.itemLabel;
      else if (text && std::strcmp(key, "description") == 0) target_ = &card_.itemText;
      else if (text && std::strcmp(key, "type") == 0) target_ = &card_.itemType;
      else if (text && itemSection_ == 'l' && std::strcmp(key, "id") == 0) target_ = &card_.itemId;
      if (target_) target_->clear();
      return true;
    }
    if (itemDepth_ >= 0 && depth > itemDepth_) return true;
    if (depth == 3) {
      if (text && std::strcmp(key, "readme_url") == 0) {
        target_ = &card_.readmeUrl;
        target_->clear();
        return true;
      }
      return false;
    }
    // The panel as it always is.
    if (depth == 5 && object && at(3, "panel", JsonType::Object) &&
        types_[4] == JsonType::Object && sectionLetter(path_[4])) {
      startItem(depth, -1, sectionLetter(path_[4]), key);
      return true;
    }
    if (depth == 4 && object && at(3, "leds", JsonType::Array)) {
      startItem(depth, -1, 'l', "");
      return true;
    }
    if (depth == 4 && text && at(3, "switch_modes", JsonType::Object)) {
      target_ = &card_.itemText;
      target_->clear();
      return true;
    }
    // The views.
    if (depth >= 4 && at(3, "panel_views", JsonType::Object)) {
      if (depth == 4 && text && std::strcmp(key, "default") == 0) {
        target_ = &card_.defaultView;
        target_->clear();
      } else if (depth == 5 && object && at(4, "items", JsonType::Array)) {
        ++viewIndex_;
        viewHasPanel_ = false;
        card_.viewId.clear();
        card_.viewName.clear();
      } else if (depth == 6 && types_[4] == JsonType::Array && viewIndex_ >= 0) {
        if (text && std::strcmp(key, "id") == 0) target_ = &card_.viewId;
        else if (text && std::strcmp(key, "name") == 0) target_ = &card_.viewName;
        else if (object && std::strcmp(key, "panel") == 0) viewHasPanel_ = true;
        if (target_) target_->clear();
      } else if (depth == 8 && object && viewIndex_ >= 0 && at(6, "panel", JsonType::Object) &&
                 types_[7] == JsonType::Object && sectionLetter(path_[7])) {
        startItem(depth, viewIndex_, sectionLetter(path_[7]), key);
      } else if (depth == 7 && object && viewIndex_ >= 0 && at(6, "leds", JsonType::Array)) {
        startItem(depth, viewIndex_, 'l', "");
      }
      return true;
    }
    return false;
  }

  void startItem(int depth, int view, char section, const char* key) {
    itemDepth_ = depth;
    itemView_ = view;
    itemSection_ = section;
    std::snprintf(itemKey_, sizeof(itemKey_), "%s", key);
    card_.itemLabel.clear();
    card_.itemText.clear();
    card_.itemType.clear();
    card_.itemId.clear();
  }

  void endPanel(JsonType type, int depth) {
    if (itemDepth_ >= 0) {
      if (depth == itemDepth_ && type == JsonType::Object) {
        itemDepth_ = -1;
        endItem();
      }
      return;
    }
    if (depth == 4 && type == JsonType::String && at(3, "switch_modes", JsonType::Object)) {
      char position[8];
      foldToAscii(path_[4], position, sizeof(position));
      const char* text = folded(card_.itemText, kPanelTextLength);
      if (position[0] && text[0]) {
        putPanel("S\t%s\t%s\n", position, text);
        panelText_ = true;
      }
    } else if (depth == 4 && type == JsonType::String && at(3, "panel_views", JsonType::Object) &&
               std::strcmp(path_[4], "default") == 0) {
      const char* id = folded(card_.defaultView, kPanelViewLength);
      if (id[0]) putPanel("W\t%s\n", id);
    } else if (depth == 5 && type == JsonType::Object && at(3, "panel_views", JsonType::Object) &&
               at(4, "items", JsonType::Array) && viewHasPanel_) {
      char id[kPanelViewLength + 1];
      std::snprintf(id, sizeof(id), "%s", folded(card_.viewId, kPanelViewLength));
      const char* name = folded(card_.viewName, kPanelViewLength);
      putPanel("V\t%d\t%s\t%s\n", viewIndex_, id, name[0] ? name : id);
    }
  }

  // Writes the knob, jack or LED just read, unless it says nothing, or is a view's and
  // says what the panel always does.
  void endItem() {
    char key[kPanelKeyLength + 1];
    if (itemSection_ == 'l') {
      foldToAscii(card_.itemId.done(), key, sizeof(key));
    } else {
      foldToAscii(itemKey_, key, sizeof(key));
    }
    for (char* p = key; *p; ++p) {
      if (*p == ' ') *p = '_';
    }
    char label[kPanelLabelLength + 1];
    std::snprintf(label, sizeof(label), "%s", folded(card_.itemLabel, kPanelLabelLength));
    char type[9];
    std::snprintf(type, sizeof(type), "%s", folded(card_.itemType, 8));
    const char* text = folded(card_.itemText, kPanelTextLength);
    if (!key[0] || (!label[0] && !text[0])) return;

    uint32_t hash = hashText(hashText(hashText(2166136261u, label), text), type);
    if (itemView_ < 0) {
      panelText_ = true;
      if (hashCount_ < kMaxHashes) {
        Hash& h = hashes_[hashCount_++];
        h.section = itemSection_;
        std::snprintf(h.key, sizeof(h.key), "%s", key);
        h.hash = hash;
      }
    } else {
      for (int i = 0; i < hashCount_; ++i) {
        const Hash& h = hashes_[i];
        if (h.section == itemSection_ && std::strcmp(h.key, key) == 0 && h.hash == hash) return;
      }
    }
    char view[8];
    if (itemView_ < 0) {
      std::snprintf(view, sizeof(view), "-");
    } else {
      std::snprintf(view, sizeof(view), "%d", itemView_);
    }
    putPanel("K\t%s\t%c\t%s\t%s\t%s\t%s\n", view, itemSection_, key, type, label, text);
  }

  bool putPanel(const char* format, ...) __attribute__((format(printf, 2, 3)));

  bool inDownloads() const {
    return types_[3] == JsonType::Array && std::strcmp(path_[3], "uf2_downloads") == 0;
  }

  // Decides whether the value being begun at `depth` inside a card is one that's wanted,
  // by its whole path from the card down.
  void select(JsonType type, int depth, const char* key) {
    const bool text = type == JsonType::String;
    const bool flag = type == JsonType::Bool;
    if (depth == 3) {
      if (text && std::strcmp(key, "id") == 0) target_ = &card_.id;
      else if (text && std::strcmp(key, "title") == 0) target_ = &card_.title;
      else if (text && std::strcmp(key, "short_description") == 0) target_ = &card_.shortDescription;
      else if (text && std::strcmp(key, "summary") == 0) target_ = &card_.summary;
      else if (flag && std::strcmp(key, "draft") == 0) target_ = &card_.draft;
      if (target_) target_->clear();
    } else if (depth == 4) {
      if (types_[3] == JsonType::Object && std::strcmp(path_[3], "metadata") == 0 && text) {
        if (std::strcmp(key, "status") == 0) target_ = &card_.status;
        else if (std::strcmp(key, "version") == 0) target_ = &card_.version;
        else if (std::strcmp(key, "creator") == 0) target_ = &card_.creator;
        else if (std::strcmp(key, "license") == 0) target_ = &card_.license;
        else if (std::strcmp(key, "updated") == 0) target_ = &card_.updated;
      } else if (types_[3] == JsonType::Object && std::strcmp(path_[3], "flash") == 0 && flag &&
                 std::strcmp(key, "requires16mb") == 0) {
        target_ = &card_.requires16;
      } else if (inDownloads() && type == JsonType::Object) {
        // A fifth download has nowhere to go; it is counted when it ends.
        current_ = card_.downloadCount < kMaxFirmwares ? &card_.downloads[card_.downloadCount]
                                                       : nullptr;
        if (current_) current_->clear();
      }
      if (target_) target_->clear();
    } else if (depth == 5) {
      if (current_ && inDownloads() && types_[4] == JsonType::Object && text) {
        if (std::strcmp(key, "name") == 0) target_ = &current_->name;
        else if (std::strcmp(key, "url") == 0) target_ = &current_->url;
        else if (std::strcmp(key, "sha256") == 0) target_ = &current_->sha;
        else if (std::strcmp(key, "flash_size") == 0) target_ = &current_->size;
      }
      if (target_) target_->clear();
    }
  }

  void endDownload() {
    Download* d = current_;
    current_ = nullptr;
    if (!d) {
      ++skipped_;
      return;
    }
    const char* sha = d->sha.done();
    const char* url = d->url.done();
    const bool shaOk = d->sha.length == 64 && !d->sha.over && isHex64(sha);
    const bool urlOk = !d->url.over && d->url.length <= kFirmwareUrlLength &&
                       std::strncmp(url, "https://", 8) == 0 && d->url.length > 8;
    bool plain = true;  // the file is split at tabs and lines, so nothing else may be in it
    for (int i = 0; i < d->url.length; ++i) {
      if (url[i] <= ' ' || url[i] > '~') plain = false;
    }
    if (!shaOk || !urlOk || !plain) {
      ++skipped_;
      return;
    }
    ++card_.downloadCount;
  }

  // Folds `field` into the scratch buffer, cut to `limit` characters.
  const char* folded(FieldBase& field, int limit, bool keepLines = false) {
    foldToAscii(field.done(), card_.scratch, limit + 1, keepLines);
    return card_.scratch;
  }

  bool put(const char* format, ...) __attribute__((format(printf, 2, 3)));

  void writeCard() {
    char id[kCardIdLength + 1];
    std::snprintf(id, sizeof(id), "%s", folded(card_.id, kCardIdLength));
    if (id[0] == '\0') return;  // nothing to know the card by
    ++cards_;

    char title[kCardTitleLength + 1];
    std::snprintf(title, sizeof(title), "%s", folded(card_.title, kCardTitleLength));
    char status = '-';
    {
      const char* s = folded(card_.status, 15);
      if (*s == 'R' || *s == 'r') status = 'R';
      else if (*s == 'B' || *s == 'b') status = 'B';
      else if (*s == 'W' || *s == 'w') status = 'W';
    }
    char version[kCardVersionLength + 1];
    std::snprintf(version, sizeof(version), "%s", folded(card_.version, kCardVersionLength));
    char creator[kCardCreatorLength + 1];
    std::snprintf(creator, sizeof(creator), "%s", folded(card_.creator, kCardCreatorLength));
    char license[kCardLicenseLength + 1];
    std::snprintf(license, sizeof(license), "%s", folded(card_.license, kCardLicenseLength));
    card_.draft.done();
    card_.requires16.done();
    char flags[3];
    int f = 0;
    if (card_.draft.data[0] == 't') flags[f++] = 'd';
    if (card_.requires16.data[0] == 't') flags[f++] = 'x';
    if (f == 0) flags[f++] = '-';
    flags[f] = '\0';

    char updated[11];
    card_.updated.done();
    isoDate(card_.updated.data, updated);
    put("C\t%s\t%s\t%c\t%s\t%s\t%s\t%s\t%s\t", id, title, status, dash(version), flags,
        dash(creator), dash(license), updated);
    put("%s\n", folded(card_.shortDescription, kCardShortLength));
    put("D\t%s\n", folded(card_.summary, kCardSummaryLength, true));
    if (panelText_) {
      if (panels_ && records_ > 0) {
        putPanel("N\t%s\n", id);
        put("P\t%lu\t%lu\n", static_cast<unsigned long>(cardStart_),
            static_cast<unsigned long>(panelsBytes_ - cardStart_));
        ++panels_written_;
      }
    } else {
      char url[kFirmwareUrlLength + 1];
      if (readmeRawUrl(card_.readmeUrl.done(), url, sizeof(url))) {
        put("R\t%s\n", url);
        ++readmes_;
      }
    }
    for (int i = 0; i < card_.downloadCount; ++i) {
      Download& d = card_.downloads[i];
      char sha[65];
      for (int k = 0; k < 64; ++k) {
        const char c = d.sha.data[k];
        sha[k] = (c >= 'A' && c <= 'F') ? static_cast<char>(c - 'A' + 'a') : c;
      }
      sha[64] = '\0';
      char name[kFirmwareNameLength + 1];
      std::snprintf(name, sizeof(name), "%s", folded(d.name, kFirmwareNameLength));
      const bool big = strcasecmp(d.size.done(), "16mb") == 0;
      put("U\t%d\t%s\t%s\t%s\n", big ? 16 : 2, sha, name, d.url.data);
      ++firmwares_;
    }
  }

  static const char* dash(const char* s) { return *s ? s : "-"; }

  struct Hash {
    char section;
    char key[kPanelKeyLength + 1];
    uint32_t hash;
  };

  Card& card_;
  std::FILE* out_;
  std::FILE* panels_;
  uint32_t panelsBytes_ = 0;  // written to panels_ so far
  uint32_t cardStart_ = 0;    // where this card's block began
  int records_ = 0;           // lines in this card's block
  bool panelText_ = false;    // its panel says something
  int itemDepth_ = -1;        // the depth of the knob, jack or LED being read, or -1
  int itemView_ = -1;
  char itemSection_ = 0;
  char itemKey_[JsonStream::kKeyLength + 1] = "";
  int viewIndex_ = -1;
  bool viewHasPanel_ = false;
  Hash hashes_[kMaxHashes];
  int hashCount_ = 0;
  int panels_written_ = 0;
  int readmes_ = 0;
  FieldBase* target_ = nullptr;
  Download* current_ = nullptr;
  char path_[kPathDepth][JsonStream::kKeyLength + 1] = {};
  JsonType types_[kPathDepth] = {};
  bool rootIsObject_ = false;
  bool inCards_ = false;
  bool inCard_ = false;
  bool sawCards_ = false;
  bool writeFailed_ = false;
  int cards_ = 0;
  int firmwares_ = 0;
  int skipped_ = 0;
};

bool IndexSink::put(const char* format, ...) {
  va_list args;
  va_start(args, format);
  const int n = std::vfprintf(out_, format, args);
  va_end(args);
  if (n < 0) writeFailed_ = true;
  return n >= 0;
}

bool IndexSink::putPanel(const char* format, ...) {
  if (!panels_) return true;
  va_list args;
  va_start(args, format);
  const int n = std::vfprintf(panels_, format, args);
  va_end(args);
  if (n < 0) {
    writeFailed_ = true;
    return false;
  }
  panelsBytes_ += static_cast<uint32_t>(n);
  ++records_;
  return true;
}

}  // namespace

void foldToAscii(const char* utf8, char* out, int size, bool keepLines) {
  if (size <= 0) return;
  Writer writer(out, size);
  const unsigned char* s = reinterpret_cast<const unsigned char*>(utf8);
  const int n = static_cast<int>(std::strlen(utf8));
  bool space = false;  // a space is owed before the next character
  int breaks = 0;      // line breaks owed (0 to 2)
  for (int i = 0; i < n && !writer.full();) {
    uint32_t code;
    i += decodeUtf8(s + i, n - i, code);
    const char* text;
    char single[2] = {0, 0};
    if (code == 0xFFFFFFFFu) {
      text = "?";
    } else if (code == '\n' && keepLines) {
      if (breaks < 2) ++breaks;
      space = false;
      continue;
    } else if (code < 0x20 || code == 0x7F || (code >= 0x80 && code < 0xA0)) {
      text = " ";
    } else if (code < 0x7F) {
      single[0] = static_cast<char>(code);
      // A backslash would read back as the start of a line break.
      if (keepLines && single[0] == '\\') single[0] = '/';
      text = single;
    } else {
      text = mapCodePoint(code);
      if (!text) text = "?";
    }
    // Spaces (from any source) wait until something follows them; around a line break they
    // are dropped.
    if (text[0] == ' ' && text[1] == '\0') {
      if (breaks == 0) space = true;
      continue;
    }
    if (text[0] == '\0') continue;
    const bool lead = !writer.empty();
    if (writer.put(text, lead ? breaks : 0, lead && space)) {
      breaks = 0;
      space = false;
    }
  }
  writer.finish();
}

namespace {

// Closes both, and removes what was written of either.
void abandon(std::FILE* out, const char* path, std::FILE* panels, const char* panelsTemp) {
  if (out) std::fclose(out);
  if (panels) std::fclose(panels);
  if (path) std::remove(path);
  if (panelsTemp) std::remove(panelsTemp);
}

}  // namespace

CatalogBuild buildCatalogIndex(const char* jsonPath, const char* indexPath,
                               CatalogProgress progress, void* context, const char* panelsPath) {
  CatalogBuild result;
  char tempPath[200];
  if (std::snprintf(tempPath, sizeof(tempPath), "%s.new", indexPath) >=
      static_cast<int>(sizeof(tempPath))) {
    return result;
  }
  char panelsTemp[200] = "";
  if (panelsPath && std::snprintf(panelsTemp, sizeof(panelsTemp), "%s.new", panelsPath) >=
                        static_cast<int>(sizeof(panelsTemp))) {
    return result;
  }
  std::FILE* in = std::fopen(jsonPath, "rb");
  if (!in) return result;
  // Three megabytes go through here. A bigger buffer underneath has the SD card asked
  // for several sectors at once, which it gives much faster than one by one.
  std::setvbuf(in, nullptr, _IOFBF, 4096);
  uint32_t total = 0;
  if (std::fseek(in, 0, SEEK_END) == 0) {
    const long size = std::ftell(in);
    if (size > 0) total = static_cast<uint32_t>(size);
  }
  std::rewind(in);
  Card* card = new (std::nothrow) Card;
  std::FILE* out = card ? std::fopen(tempPath, "wb") : nullptr;
  if (out) std::setvbuf(out, nullptr, _IOFBF, 4096);
  std::FILE* panels = nullptr;
  if (out && panelsPath) {
    panels = std::fopen(panelsTemp, "wb");
    if (panels) {
      std::setvbuf(panels, nullptr, _IOFBF, 2048);
    } else {
      abandon(out, tempPath, nullptr, nullptr);
      out = nullptr;
    }
  }
  if (!out) {
    std::fclose(in);
    delete card;
    return result;
  }

  IndexSink sink(*card, out, panels);
  JsonStream json(sink);
  bool good = std::fprintf(out, "%s\t%d\t%lu\n", kIndexMagic, kIndexVersion,
                           static_cast<unsigned long>(total)) > 0;
  char chunk[512];
  uint32_t done = 0;
  uint32_t reported = 0;
  while (good) {
    const size_t got = std::fread(chunk, 1, sizeof(chunk), in);
    if (got == 0) break;
    good = json.feed(chunk, static_cast<int>(got));
    done += static_cast<uint32_t>(got);
    if (progress && done - reported >= 65536) {
      progress(done, total, context);
      reported = done;
    }
  }
  if (good && std::ferror(in)) good = false;
  good = good && json.finish() && sink.sawCards() && !sink.writeFailed();
  if (good && std::fprintf(out, "E\t%d\n", sink.cards()) < 0) good = false;
  if (std::fclose(out) != 0) good = false;
  if (panels && std::fclose(panels) != 0) good = false;
  std::fclose(in);
  delete card;

  // The panels first: an index is only ever beside the panels it points into, or older
  // ones its blocks' N lines won't match.
  if (good && panelsPath) {
    std::remove(panelsPath);  // FAT can't rename over a file that exists
    good = std::rename(panelsTemp, panelsPath) == 0;
  }
  if (good) {
    std::remove(indexPath);
    good = std::rename(tempPath, indexPath) == 0;
  }
  if (!good) {
    abandon(nullptr, tempPath, nullptr, panelsPath ? panelsTemp : nullptr);
    return result;
  }
  if (progress) progress(total, total, context);
  result.ok = true;
  result.cards = sink.cards();
  result.firmwares = sink.firmwares();
  result.skipped = sink.skipped();
  result.panels = sink.panels();
  result.readmes = sink.readmes();
  return result;
}

bool CatalogIndex::open(const char* indexPath) {
  close();
  std::FILE* file = std::fopen(indexPath, "rb");
  if (!file) return false;
  std::setvbuf(file, nullptr, _IOFBF, 2048);
  std::unique_ptr<char[]> line(new (std::nothrow) char[kLineBytes]);
  if (!line) {
    std::fclose(file);
    return false;
  }
  int consumed;
  bool tooLong;
  uint32_t bytes = 0;
  uint32_t trailerCount = 0;
  bool good = readLine(file, line.get(), kLineBytes, consumed, tooLong) && !tooLong &&
              parseHeader(line.get(), bytes);
  // The trailer says how many cards to make room for.
  good = good && readTrailer(file, trailerCount);
  const int room = trailerCount < static_cast<uint32_t>(kMaxCards) ? static_cast<int>(trailerCount)
                                                                    : kMaxCards;
  if (good && room > 0) {
    entries_.reset(new (std::nothrow) CardEntry[room]);
    good = entries_ != nullptr;
  }
  good = good && std::fseek(file, 0, SEEK_SET) == 0 &&
         readLine(file, line.get(), kLineBytes, consumed, tooLong);

  uint32_t offset = static_cast<uint32_t>(consumed);
  uint32_t seen = 0;  // C lines, however many
  int firmwares = 0;
  bool trailer = false;
  CardEntry* current = nullptr;
  while (good && !trailer && readLine(file, line.get(), kLineBytes, consumed, tooLong)) {
    const uint32_t lineStart = offset;
    offset += static_cast<uint32_t>(consumed);
    const char type = line[0];
    if (tooLong) {
      // Nothing this writes is that long: a C line is malformed, the others are skipped.
      if (type == 'C') good = false;
      continue;
    }
    if (type == 'C' && line[1] == '\t') {
      char* f[10];
      if (splitTabs(line.get(), f, 10) < 10) {
        good = false;
        break;
      }
      current = nullptr;
      if (seen < static_cast<uint32_t>(room)) {
        current = &entries_[seen];
        *current = CardEntry();
        current->offset = lineStart;
        copyField(current->title, CardEntry::kTitleLength + 1, f[2]);
        current->status = f[3][0] ? f[3][0] : '-';
        current->draft = std::strchr(f[5], 'd') != nullptr;
        current->needs16mb = std::strchr(f[5], 'x') != nullptr;
        current->updated = dateNumber(f[8]);
      }
      ++seen;
      firmwares = 0;
    } else if (type == 'U' && line[1] == '\t') {
      if (seen == 0) {
        good = false;
      } else if (current && firmwares < kMaxFirmwares) {
        current->firmwares = static_cast<uint8_t>(++firmwares);
      }
    } else if (type == 'E' && line[1] == '\t') {
      uint32_t count;
      good = parseNumber(line.get() + 2, count) && count == seen;
      trailer = true;
    }
    // Any other line is from a newer version of the format, and is passed over.
  }
  good = good && trailer && seen == trailerCount;
  if (!good) {
    std::fclose(file);
    entries_.reset();
    count_ = 0;
    return false;
  }
  file_ = file;
  count_ = static_cast<int>(seen < static_cast<uint32_t>(kMaxCards) ? seen : kMaxCards);
  catalogBytes_ = bytes;
  return true;
}

void CatalogIndex::close() {
  if (file_) std::fclose(file_);
  file_ = nullptr;
  entries_.reset();
  count_ = 0;
  catalogBytes_ = 0;
}

const CardEntry* CatalogIndex::entry(int index) const {
  if (index < 0 || index >= count_) return nullptr;
  return &entries_[index];
}

bool CatalogIndex::read(int index, CardDetail& out) {
  const CardEntry* e = entry(index);
  if (!e || !file_ || std::fseek(file_, static_cast<long>(e->offset), SEEK_SET) != 0) {
    return false;
  }
  std::unique_ptr<char[]> line(new (std::nothrow) char[kLineBytes]);
  if (!line) return false;
  // Resets in place: a temporary CardDetail would be 2.5KB more on the stack.
  out.~CardDetail();
  new (&out) CardDetail();

  int consumed;
  bool tooLong;
  bool first = true;
  while (readLine(file_, line.get(), kLineBytes, consumed, tooLong)) {
    const char type = line[0];
    if (type == 'C' && !first) break;
    if (type == 'E') break;
    if (tooLong) {
      if (first) return false;
      continue;
    }
    if (first && !(type == 'C' && line[1] == '\t')) return false;
    if (type == 'C' && line[1] == '\t') {
      char* f[10];
      if (splitTabs(line.get(), f, 10) < 10) return false;
      copyField(out.id, sizeof(out.id), f[1]);
      copyField(out.title, sizeof(out.title), f[2]);
      out.status = f[3][0] ? f[3][0] : '-';
      copyField(out.version, sizeof(out.version), std::strcmp(f[4], "-") == 0 ? "" : f[4]);
      out.draft = std::strchr(f[5], 'd') != nullptr;
      out.needs16mb = std::strchr(f[5], 'x') != nullptr;
      copyField(out.creator, sizeof(out.creator), std::strcmp(f[6], "-") == 0 ? "" : f[6]);
      copyField(out.license, sizeof(out.license), std::strcmp(f[7], "-") == 0 ? "" : f[7]);
      copyField(out.updated, sizeof(out.updated), std::strcmp(f[8], "-") == 0 ? "" : f[8]);
      copyField(out.shortDescription, sizeof(out.shortDescription), f[9]);
      first = false;
    } else if (type == 'D' && line[1] == '\t') {
      unescapeLines(out.summary, sizeof(out.summary), line.get() + 2);
    } else if (type == 'P' && line[1] == '\t') {
      char* f[4];
      uint32_t offset;
      uint32_t length;
      if (splitTabs(line.get(), f, 4) == 3 && parseNumber(f[1], offset) &&
          parseNumber(f[2], length)) {
        out.panelOffset = offset;
        out.panelLength = length;
      }
    } else if (type == 'R' && line[1] == '\t') {
      copyField(out.readmeUrl, sizeof(out.readmeUrl), line.get() + 2);
    } else if (type == 'U' && line[1] == '\t') {
      char* f[6];
      if (splitTabs(line.get(), f, 6) < 5 || out.firmwareCount >= kMaxFirmwares) continue;
      CardFirmware& fw = out.firmwares[out.firmwareCount++];
      fw.needs16mb = std::strcmp(f[1], "16") == 0;
      copyField(fw.sha256, sizeof(fw.sha256), f[2]);
      copyField(fw.name, sizeof(fw.name), f[3]);
      copyField(fw.url, sizeof(fw.url), f[4]);
    }
  }
  return !first;
}

bool catalogIndexIsCurrent(const char* indexPath, uint32_t catalogBytes) {
  std::FILE* file = std::fopen(indexPath, "rb");
  if (!file) return false;
  char line[96];
  int consumed;
  bool tooLong;
  uint32_t bytes = 0;
  uint32_t cards;
  const bool good = readLine(file, line, sizeof(line), consumed, tooLong) && !tooLong &&
                    parseHeader(line, bytes) && bytes == catalogBytes &&
                    readTrailer(file, cards);
  std::fclose(file);
  return good;
}

bool firmwarePath(const char* root, const char* sha256, char* out, int size) {
  if (!root || !sha256 || !out || size <= 0) return false;
  if (std::strlen(sha256) != 64 || !isHex64(sha256)) return false;
  const int n = std::snprintf(out, static_cast<size_t>(size), "%s/%s/%s.uf2", root,
                              kFirmwareFolder, sha256);
  return n > 0 && n < size;
}

bool readmeRawUrl(const char* pageUrl, char* out, int size) {
  if (!pageUrl || !out || size <= 0) return false;
  out[0] = '\0';
  static const char kRaw[] = "https://raw.githubusercontent.com/";
  static const char kPage[] = "https://github.com/";
  int n = -1;
  if (std::strncmp(pageUrl, kRaw, sizeof(kRaw) - 1) == 0) {
    n = std::snprintf(out, static_cast<size_t>(size), "%s", pageUrl);
  } else if (std::strncmp(pageUrl, kPage, sizeof(kPage) - 1) == 0) {
    // <owner>/<repo>/blob/<ref>/<path>
    const char* owner = pageUrl + sizeof(kPage) - 1;
    const char* slash1 = std::strchr(owner, '/');
    const char* slash2 = slash1 ? std::strchr(slash1 + 1, '/') : nullptr;
    if (!slash1 || !slash2 || slash1 == owner || slash2 == slash1 + 1 ||
        std::strncmp(slash2, "/blob/", 6) != 0 || slash2[6] == '\0' || slash2[6] == '/') {
      return false;
    }
    const char* rest = slash2 + 6;
    const char* file = std::strchr(rest, '/');
    if (!file || file[1] == '\0') return false;  // a ref with no file after it
    n = std::snprintf(out, static_cast<size_t>(size), "%s%.*s/%s", kRaw,
                      static_cast<int>(slash2 - owner), owner, rest);
  }
  const int length = static_cast<int>(sizeof(kRaw) - 1);
  bool good = n > length && n < size && n <= kFirmwareUrlLength;
  for (int i = 0; good && i < n; ++i) {
    if (out[i] <= ' ' || out[i] > '~') good = false;
  }
  if (!good) out[0] = '\0';
  return good;
}

namespace {

// "<root>/<folder>/<id><extension>", with the id's characters other than letters, digits,
// '-' and '_' made '_', and the id cut to kCardIdLength.
bool cardFilePath(const char* root, const char* folder, const char* cardId,
                  const char* extension, char* out, int size) {
  if (!root || !cardId || !cardId[0] || !out || size <= 0) return false;
  char name[kCardIdLength + 1];
  int n = 0;
  for (const char* p = cardId; *p && n < kCardIdLength; ++p) {
    const char c = *p;
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9') || c == '-' || c == '_';
    name[n++] = plain ? c : '_';
  }
  name[n] = '\0';
  const int written = std::snprintf(out, static_cast<size_t>(size), "%s/%s/%s%s", root, folder,
                                    name, extension);
  return written > 0 && written < size;
}

}  // namespace

bool readmePath(const char* root, const char* cardId, char* out, int size) {
  return cardFilePath(root, kReadmeFolder, cardId, ".md", out, size);
}

bool notePath(const char* root, const char* cardId, char* out, int size) {
  return cardFilePath(root, kNotesFolder, cardId, ".txt", out, size);
}

int foldPlainText(const char* utf8, int length, char* out, int size, bool& cut) {
  cut = false;
  if (!out || size <= 0) return 0;
  const unsigned char* s = reinterpret_cast<const unsigned char*>(utf8);
  const int n = utf8 && length > 0 ? length : 0;
  int i = 0;
  if (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) i = 3;
  int written = 0;
  while (i < n) {
    uint32_t code;
    i += decodeUtf8(s + i, n - i, code);
    const char* text;
    char single[2] = {0, 0};
    if (code == 0xFFFFFFFFu) {
      text = "?";
    } else if (code == '\n') {
      text = "\n";
    } else if (code == '\t') {
      text = " ";
    } else if (code < 0x20 || code == 0x7F || (code >= 0x80 && code < 0xA0)) {
      continue;
    } else if (code < 0x7F) {
      single[0] = static_cast<char>(code);
      text = single;
    } else {
      text = mapCodePoint(code);
      if (!text) text = "?";
    }
    const int need = static_cast<int>(std::strlen(text));
    if (written + need > size - 1) {
      cut = true;
      break;
    }
    std::memcpy(out + written, text, static_cast<size_t>(need));
    written += need;
  }
  out[written] = '\0';
  return written;
}

}  // namespace cards
