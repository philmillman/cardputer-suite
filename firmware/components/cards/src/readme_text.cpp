#include "cards/readme_text.h"

#include <strings.h>

#include <cstring>
#include <memory>
#include <new>

#include "cards/catalog.h"

namespace cards {

namespace {

// Lines longer than this are cut; a README's lines rarely come close.
constexpr int kLineBytes = 1024;

// The HTML elements left out with everything inside them.
const char* const kDropped[] = {"video", "iframe", "audio", "picture", "object", "svg",
                                "script", "style"};

bool isSpace(char c) { return c == ' ' || c == '\t'; }
bool isWordChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         static_cast<unsigned char>(c) >= 0x80;
}

const char* skipSpaces(const char* p) {
  while (isSpace(*p)) ++p;
  return p;
}

bool startsWithNoCase(const char* text, const char* prefix) {
  return strncasecmp(text, prefix, std::strlen(prefix)) == 0;
}

// The text from `p` to the bracket that closes the one at p[-1], minding nested ones.
// Returns where the closing bracket is, or null.
const char* closing(const char* p, char open, char close) {
  int depth = 1;
  for (; *p; ++p) {
    if (*p == '\\' && p[1]) {
      ++p;
    } else if (*p == open) {
      ++depth;
    } else if (*p == close && --depth == 0) {
      return p;
    }
  }
  return nullptr;
}

bool isVideoUrl(const char* url, int length) {
  static const char* const kHosts[] = {"youtube.com", "youtu.be", "vimeo.com"};
  for (const char* host : kHosts) {
    const int n = static_cast<int>(std::strlen(host));
    for (int i = 0; i + n <= length; ++i) {
      if (strncasecmp(url + i, host, static_cast<size_t>(n)) == 0) return true;
    }
  }
  return false;
}

// A small string to build a line in.
class Line {
 public:
  explicit Line(char* buffer) : data_(buffer) { data_[0] = '\0'; }
  void add(char c) {
    if (length_ < kLineBytes - 1) {
      data_[length_++] = c;
      data_[length_] = '\0';
    }
  }
  void add(const char* text, int n) {
    for (int i = 0; i < n; ++i) add(text[i]);
  }
  void add(const char* text) { add(text, static_cast<int>(std::strlen(text))); }
  void clear() {
    length_ = 0;
    data_[0] = '\0';
  }
  const char* text() const { return data_; }
  int length() const { return length_; }

 private:
  char* data_;
  int length_ = 0;
};

class Converter {
 public:
  Converter(char* out, int size) : out_(out), room_(size - 1) { out_[0] = '\0'; }

  char* lineBuffer() { return line_; }

  // One line of the README, without its line break.
  void feed(char* line) {
    if (full_) return;
    // Inside a code block, lines are kept as they are. A block can sit in a quote.
    char* body = line;
    bool quoted = false;
    for (body = const_cast<char*>(skipSpaces(body)); *body == '>';) {
      body = const_cast<char*>(skipSpaces(body + 1));
      quoted = true;
    }
    if (fence_[0]) {
      if (std::strncmp(body, fence_, std::strlen(fence_)) == 0) {
        fence_[0] = '\0';
        blank();
      } else {
        emit("  ", fenceQuoted_ && quoted ? body : line, false);
      }
      return;
    }
    if (!comment_ && !dropping_[0] &&
        (std::strncmp(body, "```", 3) == 0 || std::strncmp(body, "~~~", 3) == 0)) {
      std::memcpy(fence_, body, 3);
      fence_[3] = '\0';
      fenceQuoted_ = quoted;
      blank();
      return;
    }

    // HTML that runs over lines first, then everything else on what's left.
    Line text(text_);
    stripHtml(line, text);
    char* p = const_cast<char*>(text.text());

    const bool wasEmpty = *skipSpaces(line) == '\0';
    p = const_cast<char*>(skipSpaces(p));
    if (*p == '\0') {
      if (wasEmpty) blank();
      return;
    }
    // "> quoted", any depth.
    while (*p == '>') p = const_cast<char*>(skipSpaces(p + 1));

    if (isRule(p)) {
      blank();
      return;
    }
    if (isTableSeparator(p)) {
      // The row above was the table's header: take it back.
      if (lastWasTableRow_) unwrite();
      lastWasTableRow_ = false;
      return;
    }
    lastWasTableRow_ = false;

    // A reference link's address on its own line: [name]: https://...
    if (*p == '[') {
      const char* end = closing(p + 1, '[', ']');
      if (end && end[1] == ':') return;
    }

    if (*p == '#') {
      int level = 0;
      while (p[level] == '#') ++level;
      if (level <= 6 && (p[level] == ' ' || p[level] == '\0')) {
        char* body = const_cast<char*>(skipSpaces(p + level));
        // Closing #s, as in "## Title ##".
        int n = static_cast<int>(std::strlen(body));
        while (n > 0 && body[n - 1] == '#') --n;
        while (n > 0 && isSpace(body[n - 1])) --n;
        body[n] = '\0';
        Line heading(cell_);
        inlineText(body, std::strlen(body), heading);
        blank();
        emit("# ", heading.text(), false);
        blank();
        return;
      }
    }

    const char* prefix = "";
    char number[8] = "";
    if ((*p == '-' || *p == '*' || *p == '+') && isSpace(p[1])) {
      prefix = "- ";
      p = const_cast<char*>(skipSpaces(p + 2));
    } else {
      int digits = 0;
      while (digits < 4 && p[digits] >= '0' && p[digits] <= '9') ++digits;
      if (digits > 0 && (p[digits] == '.' || p[digits] == ')') && isSpace(p[digits + 1])) {
        std::memcpy(number, p, static_cast<size_t>(digits));
        number[digits] = '.';
        number[digits + 1] = ' ';
        number[digits + 2] = '\0';
        prefix = number;
        p = const_cast<char*>(skipSpaces(p + digits + 2));
      }
    }

    if (*p == '|') {
      tableRow(p);
      return;
    }
    // A video's address alone on a line goes, as a picture would.
    Line words_(cell_);
    inlineText(p, std::strlen(p), words_);
    const char* words = skipSpaces(words_.text());
    if (*words == '\0') return;
    if (std::strncmp(words, "http", 4) == 0 && !std::strchr(words, ' ') &&
        isVideoUrl(words, static_cast<int>(std::strlen(words)))) {
      return;
    }
    // A paragraph's lines are one line here: the screen wraps them its own way.
    emit(prefix, words, prefix[0] == '\0');
    joinable_ = true;
  }

  // A line of '=' or '-' under some words makes them a heading.
  bool underline(const char* line) {
    const char* p = skipSpaces(line);
    if (*p != '=' && *p != '-') return false;
    const char c = *p;
    while (*p == c) ++p;
    return *skipSpaces(p) == '\0';
  }

  void finish() {
    // No blank line at the end.
    while (length_ > 0 && out_[length_ - 1] == '\n') --length_;
    out_[length_] = '\0';
  }

  bool full() const { return full_; }

  // Where the last line written began, so a setext heading can be made one after the fact.
  void makeLastAHeading() {
    if (lastStart_ < 0 || lastWasHeading_) return;
    const int start = lastStart_;
    const int n = length_ - start;
    if (n <= 0 || n + 2 > room_ - start) return;
    std::memmove(out_ + start + 2, out_ + start, static_cast<size_t>(n));
    out_[start] = '#';
    out_[start + 1] = ' ';
    length_ += 2;
    out_[length_] = '\0';
    lastWasHeading_ = true;
    plain_ = false;
    // A blank line under it, as for any other heading.
    blank();
  }

  // The last line was a plain paragraph's, with nothing between it and this one.
  bool lastWasText() const { return lastStart_ >= 0 && plain_ && !blankOwed_; }

 private:
  // Copies `line` to `out` without HTML comments, the elements in kDropped (and all inside
  // them, over as many lines as they take), or any other tag. A <br> is a space.
  void stripHtml(const char* line, Line& out) {
    const char* p = line;
    while (*p) {
      if (comment_) {
        const char* end = std::strstr(p, "-->");
        if (!end) return;
        comment_ = false;
        p = end + 3;
        continue;
      }
      if (dropping_[0]) {
        // Look for its closing tag, or the end of a tag that closes itself.
        char close[16];
        std::snprintf(close, sizeof(close), "</%s", dropping_);
        const char* end = nullptr;
        for (const char* q = p; *q; ++q) {
          if (strncasecmp(q, close, std::strlen(close)) == 0) {
            end = std::strchr(q, '>');
            break;
          }
        }
        if (!end) return;
        dropping_[0] = '\0';
        p = end + 1;
        continue;
      }
      if (std::strncmp(p, "<!--", 4) == 0) {
        comment_ = true;
        p += 4;
        continue;
      }
      if (*p == '<' && (p[1] == '/' || (p[1] >= 'a' && p[1] <= 'z') || (p[1] >= 'A' && p[1] <= 'Z'))) {
        const char* end = std::strchr(p, '>');
        // An address in angle brackets is kept, as the address.
        if (end && (startsWithNoCase(p + 1, "http://") || startsWithNoCase(p + 1, "https://"))) {
          out.add(p + 1, static_cast<int>(end - p - 1));
          p = end + 1;
          continue;
        }
        if (end) {
          const char* name = p + 1;
          bool dropped = false;
          for (const char* tag : kDropped) {
            const size_t n = std::strlen(tag);
            if (strncasecmp(name, tag, n) == 0 && !isWordChar(name[n])) {
              // <video ... /> closes itself; anything else runs to its </video>.
              if (end[-1] != '/') std::snprintf(dropping_, sizeof(dropping_), "%s", tag);
              dropped = true;
              break;
            }
          }
          if (!dropped && (startsWithNoCase(name, "br") && !isWordChar(name[2]))) out.add(' ');
          p = end + 1;
          // The rest of a dropped element's line is looked at again for its closing tag.
          continue;
        }
      }
      out.add(*p++);
    }
  }

  // Bold, italics, code marks, links and pictures, from `n` characters at `p`, into `out`.
  void inlineText(const char* p, size_t n, Line& out) {
    const char* end = p + n;
    while (p < end && *p) {
      const char c = *p;
      if (c == '\\' && p + 1 < end && std::strchr("\\`*_{}[]()#+-.!|<>~", p[1])) {
        out.add(p[1]);
        p += 2;
        continue;
      }
      if (c == '!' && p[1] == '[') {
        // A picture goes, alt text and all.
        const char* close = closing(p + 2, '[', ']');
        if (close) {
          p = skipLinkTarget(close + 1, end);
          continue;
        }
      }
      if (c == '[') {
        const char* close = closing(p + 1, '[', ']');
        if (close && (close[1] == '(' || close[1] == '[')) {
          // The link's words, which may themselves hold a picture.
          inlineText(p + 1, static_cast<size_t>(close - p - 1), out);
          p = skipLinkTarget(close + 1, end);
          continue;
        }
      }
      if (c == '`') {
        ++p;
        continue;
      }
      if ((c == '*' || c == '_' || c == '~') && p + 1 < end && p[1] == c) {
        p += 2;  // ** __ ~~
        continue;
      }
      if (c == '*' || c == '_') {
        // Emphasis, not a multiplication or a snake_case name: at the start of a word or
        // the end of one, but not inside one.
        const char before = out.length() > 0 ? out.text()[out.length() - 1] : ' ';
        const char after = p + 1 < end ? p[1] : ' ';
        const bool opens = !isWordChar(before) && !isSpace(after) && after != '\0';
        const bool closes = isWordChar(before) && !isWordChar(after);
        if (opens || closes) {
          ++p;
          continue;
        }
      }
      out.add(c);
      ++p;
    }
  }

  // Past a link's (address "title") or [reference], from just after its ']'.
  static const char* skipLinkTarget(const char* p, const char* end) {
    if (p < end && (*p == '(' || *p == '[')) {
      const char open = *p;
      const char* close = closing(p + 1, open, open == '(' ? ')' : ']');
      if (close && close < end) return close + 1;
    }
    return p;
  }

  static bool isRule(const char* p) {
    const char c = *p;
    if (c != '-' && c != '*' && c != '_') return false;
    int marks = 0;
    for (; *p; ++p) {
      if (*p == c) {
        ++marks;
      } else if (!isSpace(*p)) {
        return false;
      }
    }
    return marks >= 3;
  }

  static bool isTableSeparator(const char* p) {
    bool dash = false;
    bool pipe = false;
    for (; *p; ++p) {
      if (*p == '-') dash = true;
      else if (*p == '|') pipe = true;
      else if (*p != ':' && !isSpace(*p)) return false;
    }
    return dash && pipe;
  }

  // "| Knob X | Drive | more |" becomes "Knob X: Drive - more".
  void tableRow(const char* p) {
    Line row(row_);
    int cells = 0;  // the ones with something in them
    ++p;            // the leading '|'
    while (*p) {
      const char* start = p;
      while (*p && !(*p == '|' && (p == start || p[-1] != '\\'))) ++p;
      const char* cellEnd = p;
      if (*p == '|') ++p;
      Line cell(cell_);
      inlineText(start, static_cast<size_t>(cellEnd - start), cell);
      foldToAscii(cell.text(), cellFolded_, kLineBytes);
      if (cellFolded_[0] == '\0') continue;
      if (cells == 1) row.add(": ");
      if (cells > 1) row.add(" - ");
      row.add(cellFolded_);
      ++cells;
    }
    if (row.length() == 0) return;
    emit("", row.text(), false);
    lastWasTableRow_ = true;
    plain_ = false;
  }

  // Writes a line: `prefix` and then `text` folded to ASCII. With `join`, onto the end of
  // the line before when that was a paragraph's or a list item's with nothing between.
  void emit(const char* prefix, const char* text, bool join) {
    char* folded = folded_;
    foldToAscii(text, folded, kLineBytes);
    if (folded[0] == '\0') return;
    const bool onto = join && joinable_ && !blankOwed_ && lastStart_ >= 0;
    const int lead = onto ? 1 : length_ > 0 ? (blankOwed_ ? 2 : 1) : 0;
    const int need = lead + static_cast<int>(std::strlen(prefix)) +
                     static_cast<int>(std::strlen(folded));
    if (length_ + need > room_) {
      full_ = true;
      return;
    }
    if (onto) {
      out_[length_++] = ' ';
    } else {
      if (length_ > 0) {
        if (blankOwed_) out_[length_++] = '\n';
        out_[length_++] = '\n';
      }
      lastStart_ = length_;
      lastWasHeading_ = prefix[0] == '#';
      plain_ = prefix[0] == '\0';
    }
    blankOwed_ = false;
    joinable_ = false;
    for (const char* s = prefix; *s; ++s) out_[length_++] = *s;
    for (const char* s = folded; *s; ++s) out_[length_++] = *s;
    out_[length_] = '\0';
  }

  // Takes back the line last written (a table's header row).
  void unwrite() {
    if (lastStart_ < 0) return;
    length_ = lastStart_;
    while (length_ > 0 && out_[length_ - 1] == '\n') --length_;
    // The gap before the table stays.
    if (lastStart_ - length_ >= 2) blankOwed_ = true;
    out_[length_] = '\0';
    lastStart_ = -1;
  }

  void blank() {
    if (length_ > 0) blankOwed_ = true;
    joinable_ = false;
  }

  char* out_;
  int room_;
  int length_ = 0;
  bool full_ = false;
  bool blankOwed_ = false;
  int lastStart_ = -1;
  bool lastWasHeading_ = false;
  bool plain_ = false;
  bool joinable_ = false;  // the last line can take the next paragraph line onto its end
  bool fenceQuoted_ = false;
  bool lastWasTableRow_ = false;
  char fence_[4] = "";
  bool comment_ = false;
  char dropping_[12] = "";
  // About 6KB, so the converter is made on the heap.
  char line_[kLineBytes];
  char text_[kLineBytes];
  char cell_[kLineBytes];
  char row_[kLineBytes];
  char cellFolded_[kLineBytes];
  char folded_[kLineBytes];
};

}  // namespace

void readmeToText(const char* markdown, char* out, int size) {
  if (!out || size <= 0) return;
  out[0] = '\0';
  if (!markdown || size == 1) return;
  std::unique_ptr<Converter> converter(new (std::nothrow) Converter(out, size));
  if (!converter) return;
  char* line = converter->lineBuffer();
  const char* p = markdown;
  while (*p && !converter->full()) {
    const char* end = p;
    while (*end && *end != '\n') ++end;
    int n = static_cast<int>(end - p);
    if (n > 0 && p[n - 1] == '\r') --n;
    if (n > kLineBytes - 1) n = kLineBytes - 1;
    std::memcpy(line, p, static_cast<size_t>(n));
    line[n] = '\0';
    if (converter->lastWasText() && converter->underline(line)) {
      converter->makeLastAHeading();
    } else {
      converter->feed(line);
    }
    p = *end ? end + 1 : end;
  }
  converter->finish();
}

}  // namespace cards
