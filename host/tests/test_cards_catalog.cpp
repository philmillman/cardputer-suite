#include <sys/stat.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "cards/catalog.h"
#include "cards/json_stream.h"
#include "test.h"

using namespace cards;

namespace {

// ---- JSON ----------------------------------------------------------------------------------

// Writes each event as text: +<type><depth>['key'], =<text>, -<type><depth>. Text pieces are
// joined, so the trace doesn't depend on how the text was cut.
class Trace : public JsonSink {
 public:
  std::string trace;
  size_t longestPiece = 0;
  std::vector<size_t> pieces;
  int calls = 0;

  void onBegin(JsonType type, int depth, const char* key) override {
    ++calls;
    flushText();
    trace += '+';
    trace += letter(type);
    trace += std::to_string(depth);
    if (*key) trace += std::string("'") + key + "'";
    trace += ';';
  }
  void onText(const char* text, int length) override {
    ++calls;
    pending.append(text, static_cast<size_t>(length));
    pieces.push_back(static_cast<size_t>(length));
    if (static_cast<size_t>(length) > longestPiece) longestPiece = static_cast<size_t>(length);
  }
  void onEnd(JsonType type, int depth) override {
    ++calls;
    flushText();
    trace += '-';
    trace += letter(type);
    trace += std::to_string(depth);
    trace += ';';
  }

 private:
  static char letter(JsonType t) { return "OASNBZ"[static_cast<int>(t)]; }
  void flushText() {
    if (!pending.empty()) trace += "=" + pending + ";";
    pending.clear();
  }
  std::string pending;
};

struct Parsed {
  bool fed = true;
  bool finished = false;
  bool failed = false;
  std::string trace;
  size_t longestPiece = 0;
};

Parsed parse(const std::string& doc, size_t chunk) {
  Trace sink;
  JsonStream json(sink);
  Parsed p;
  for (size_t at = 0; at < doc.size() && p.fed; at += chunk) {
    const size_t n = std::min(chunk, doc.size() - at);
    p.fed = json.feed(doc.data() + at, static_cast<int>(n));
  }
  p.finished = json.finish();
  p.failed = json.failed();
  p.trace = sink.trace;
  p.longestPiece = sink.longestPiece;
  return p;
}

Parsed parse(const std::string& doc) { return parse(doc, doc.size() ? doc.size() : 1); }

// The same text fed in different chunk sizes must give the same trace.
void expectChunkIndependent(const std::string& doc) {
  const Parsed whole = parse(doc);
  for (size_t chunk : {1u, 2u, 3u, 7u, 64u}) {
    const Parsed p = parse(doc, chunk);
    CHECK(p.trace == whole.trace);
    CHECK(p.fed == whole.fed);
    CHECK(p.finished == whole.finished);
  }
}

// ---- files ---------------------------------------------------------------------------------

std::string path(const char* name) {
  mkdir("build", 0755);
  return std::string("build/ct_") + name;
}

void writeFile(const std::string& file, const std::string& text) {
  std::FILE* f = std::fopen(file.c_str(), "wb");
  if (!f) return;
  std::fwrite(text.data(), 1, text.size(), f);
  std::fclose(f);
}

std::string readFile(const std::string& file) {
  std::string text;
  std::FILE* f = std::fopen(file.c_str(), "rb");
  if (!f) return text;
  char buffer[512];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) text.append(buffer, n);
  std::fclose(f);
  return text;
}

bool exists(const std::string& file) {
  struct stat info;
  return stat(file.c_str(), &info) == 0;
}

std::string fold(const char* text, int size = 256, bool keepLines = false) {
  std::vector<char> out(static_cast<size_t>(size) + 4, 'Z');
  foldToAscii(text, out.data(), size, keepLines);
  // Nothing may be written past `size`.
  for (int i = size; i < size + 4; ++i) CHECK(out[static_cast<size_t>(i)] == 'Z');
  return std::string(out.data());
}

const char* kShaA = "ABCDEF0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789";
const char* kShaAlower = "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789";
const char* kShaB = "1111111111111111111111111111111111111111111111111111111111111111";
const char* kShaC = "2222222222222222222222222222222222222222222222222222222222222222";

std::string download(const char* name, const char* sha, const char* extra = "") {
  return std::string("{\"name\":\"") + name + "\",\"url\":\"https://example.org/" + name +
         ".uf2\",\"sha256\":\"" + sha + "\"" + extra + "}";
}

// Builds an index from `json`; the files are removed afterwards.
struct Built {
  CatalogBuild result;
  std::string index;
};
Built build(const std::string& json, const char* name) {
  const std::string jsonPath = path((std::string(name) + ".json").c_str());
  const std::string indexPath = path((std::string(name) + ".txt").c_str());
  writeFile(jsonPath, json);
  Built b;
  b.result = buildCatalogIndex(jsonPath.c_str(), indexPath.c_str());
  b.index = readFile(indexPath);
  CHECK(!exists(indexPath + ".new"));
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
  return b;
}

}  // namespace

// ---- JsonStream tests ------------------------------------------------------------------------

TEST(cards_json_events_small_document) {
  const Parsed p = parse("{\"a\":1,\"b\":[true,\"x\"],\"c\":{},\"d\":[],\"e\":null}");
  CHECK(p.finished);
  CHECK(p.trace ==
        "+O0;+N1'a';=1;-N1;+A1'b';+B2;=true;-B2;+S2;=x;-S2;-A1;+O1'c';-O1;+A1'd';-A1;"
        "+Z1'e';=null;-Z1;-O0;");
}

TEST(cards_json_top_level_values) {
  CHECK(parse("42").finished);
  CHECK(parse("42").trace == "+N0;=42;-N0;");
  CHECK(parse("  -1.5e+3  ").trace == "+N0;=-1.5e+3;-N0;");
  CHECK(parse("true").trace == "+B0;=true;-B0;");
  CHECK(parse("false\n").trace == "+B0;=false;-B0;");
  CHECK(parse("null").trace == "+Z0;=null;-Z0;");
  CHECK(parse("\"hi\"").trace == "+S0;=hi;-S0;");
  CHECK(parse("\"\"").trace == "+S0;-S0;");
  CHECK(parse("{}").trace == "+O0;-O0;");
  CHECK(parse("[ ]").trace == "+A0;-A0;");
  expectChunkIndependent("42");
  expectChunkIndependent("false");
}

TEST(cards_json_literals_before_delimiters) {
  CHECK(parse("[1,2 ,3\n]").trace ==
        "+A0;+N1;=1;-N1;+N1;=2;-N1;+N1;=3;-N1;-A0;");
  CHECK(parse("{\"a\":1}").trace == "+O0;+N1'a';=1;-N1;-O0;");
  CHECK(parse("{\"a\":true,\"b\":null}").finished);
  CHECK(parse("[true]").finished);
  CHECK(parse("[null\t,false]").finished);
}

TEST(cards_json_escapes_and_unicode) {
  CHECK(parse("\"a\\\"\\\\\\/\\b\\f\\n\\r\\t\"").trace ==
        std::string("+S0;=a\"\\/\b\f\n\r\t;-S0;"));
  CHECK(parse("\"\\u00e9\"").trace == "+S0;=\xC3\xA9;-S0;");
  CHECK(parse("\"\\u20AC\"").trace == "+S0;=\xE2\x82\xAC;-S0;");
  CHECK(parse("\"\\ud83d\\ude00\"").trace == "+S0;=\xF0\x9F\x98\x80;-S0;");
  CHECK(parse("\"caf\xC3\xA9\"").trace == "+S0;=caf\xC3\xA9;-S0;");  // raw UTF-8 passes
  CHECK(parse("\"\\u0041\"").trace == "+S0;=A;-S0;");
}

TEST(cards_json_chunking_is_invisible) {
  const std::vector<std::string> docs = {
      "{\"a\":[1,-2.5e+3,true,false,null,\"s\\n\\\"\\\\\\/\\b\\f\\r\\t\\u00e9\\ud83d\\ude00\"],"
      "\"b\":{},\"c\":[],\"k\":\"v\"}",
      "[\"caf\xC3\xA9 \xE2\x82\xAC\",12345,{\"x\":{\"y\":[[],{}]}},true]",
      "{\"" + std::string(40, 'k') + "\":\"" + std::string(300, 'z') + "\"}",
      "[\"\\ud83d\\ude00\\ud83d\\ude00\\u00e9\",\"\\u0000\"]",
      "  { \"a\" : [ 1 , 2 ] , \"b\" : \"c\" }  ",
  };
  for (const std::string& doc : docs) {
    CHECK(parse(doc).finished);
    expectChunkIndependent(doc);
  }
}

TEST(cards_json_long_string_pieces) {
  const std::string text(300, 'q');
  const Parsed p = parse("\"" + text + "\"");
  CHECK(p.trace == "+S0;=" + text + ";-S0;");
  CHECK(p.longestPiece <= static_cast<size_t>(JsonStream::kPieceBytes));
  CHECK(parse("\"" + text + "\"", 1).longestPiece <= 64u);
  CHECK(parse("\"" + text + "\"", 5).trace == p.trace);
  // A number can be long too.
  const std::string number(150, '7');
  CHECK(parse(number).trace == "+N0;=" + number + ";-N0;");
  CHECK(parse(number, 1).longestPiece <= 64u);
}

TEST(cards_json_generated_utf8_is_not_split) {
  // 63 characters leave room for one byte, so the two-byte e-acute has to start a new piece.
  class Pieces : public JsonSink {
   public:
    std::vector<std::string> pieces;
    void onBegin(JsonType, int, const char*) override {}
    void onText(const char* t, int n) override { pieces.emplace_back(t, static_cast<size_t>(n)); }
    void onEnd(JsonType, int) override {}
  } sink;
  JsonStream json(sink);
  const std::string doc = "\"" + std::string(63, 'a') + "\\u00e9\\ud83d\\ude00b\"";
  for (char c : doc) CHECK(json.feed(&c, 1));
  CHECK(json.finish());
  CHECK_EQ(sink.pieces.size(), 2);
  CHECK_EQ(sink.pieces[0].size(), 63);
  CHECK(sink.pieces[1] == "\xC3\xA9\xF0\x9F\x98\x80" "b");
}

TEST(cards_json_key_is_cut) {
  const std::string key40(40, 'k');
  const Parsed p = parse("{\"" + key40 + "\":1}");
  CHECK(p.finished);
  CHECK(p.trace == "+O0;+N1'" + std::string(31, 'k') + "';=1;-N1;-O0;");
  const std::string key31(31, 'j');
  CHECK(parse("{\"" + key31 + "\":1}").trace == "+O0;+N1'" + key31 + "';=1;-N1;-O0;");
  // A key with an escape.
  CHECK(parse("{\"a\\u00e9\":1}").trace == "+O0;+N1'a\xC3\xA9';=1;-N1;-O0;");
  // The key belongs to the next value only.
  CHECK(parse("{\"a\":[1,2]}").trace == "+O0;+A1'a';+N2;=1;-N2;+N2;=2;-N2;-A1;-O0;");
}

TEST(cards_json_depth_limit) {
  const int max = JsonStream::kMaxDepth;
  CHECK(parse(std::string(static_cast<size_t>(max), '[') + std::string(static_cast<size_t>(max), ']'))
            .finished);
  const Parsed deep = parse(std::string(static_cast<size_t>(max + 1), '['));
  CHECK(deep.failed);
  CHECK(!deep.fed);
  std::string objects;
  for (int i = 0; i < max; ++i) objects += "{\"a\":";
  objects += "1";
  for (int i = 0; i < max; ++i) objects += "}";
  CHECK(parse(objects).finished);
  CHECK(parse("{\"a\":" + objects + "}").failed);
  // Mixed containers, and the depth numbers in the events.
  CHECK(parse("[{\"a\":[{}]}]").trace == "+A0;+O1;+A2'a';+O3;-O3;-A2;-O1;-A0;");
  expectChunkIndependent(objects);
}

TEST(cards_json_errors) {
  const char* bad[] = {
      "{a:1}",          "[1,]",          "[1 2]",       "{\"a\" 1}",      "{\"a\":}",
      "[}",             "{]",            "]",           "}",              "{\"a\":1,}",
      "[,1]",           "{,}",           "\"\\x\"",     "\"\\ud800x\"",   "\"\\udc00\"",
      "\"\\ud800\\u0041\"", "\"\\ud800\"", "\"\\ud800\\n\"", "\"\\u12G4\"", "\"a\x01\"",
      "\"a\nb\"",       "1 2",           "{} x",        "[] []",          "\"a\" \"b\"",
      "trux",           "truee",         "[nulll]",     "tru ",           "@",
      "[1;2]",          "{\"a\":1 \"b\":2}", "{1:2}",   "[1}",            "{\"a\":[}",
      "nul]",           "falsy",         "[\"a\"\"b\"]", "{\"a\"::1}",
  };
  for (const char* doc : bad) {
    const std::string text = doc;
    Parsed p = parse(text);
    if (p.finished || !p.failed) {
      std::printf("  not rejected: %s\n", doc);
    }
    CHECK(!p.finished);
    CHECK(p.failed);
    // Fed a byte at a time it fails just as well, after the same events.
    const Parsed q = parse(text, 1);
    CHECK(q.failed);
    CHECK(q.trace == p.trace);
  }
}

TEST(cards_json_truncated_input_does_not_finish) {
  const char* cut[] = {"", "   ", "{", "[", "[1,", "{\"a\"", "{\"a\":", "{\"a\":1", "\"abc",
                       "\"a\\", "\"a\\u00", "\"\\ud83d", "[1", "{\"a\":[1]"};
  for (const char* doc : cut) {
    const Parsed p = parse(doc);
    CHECK(!p.finished);
    CHECK(!p.failed);  // it isn't wrong so far, just unfinished
    CHECK(p.fed);
  }
  // Whitespace around a good value is fine.
  CHECK(parse("\n [1] \r\n").finished);
}

TEST(cards_json_nothing_after_failure) {
  Trace sink;
  JsonStream json(sink);
  CHECK(json.feed("[1,", 3));
  CHECK(!json.feed("}", 1));
  CHECK(json.failed());
  const int calls = sink.calls;
  CHECK(!json.feed("2]", 2));
  CHECK(!json.feed("", 0));
  CHECK(!json.finish());
  CHECK_EQ(sink.calls, calls);
}

TEST(cards_json_finish_only_once_complete) {
  Trace sink;
  JsonStream json(sink);
  CHECK(json.feed("12", 2));
  CHECK(!json.failed());
  CHECK(json.finish());  // a number at the end of the input is closed by finish
  CHECK(sink.trace == "+N0;=12;-N0;");
  Trace sink2;
  JsonStream two(sink2);
  CHECK(two.feed("[12", 3));
  CHECK(!two.finish());
}

// ---- foldToAscii -----------------------------------------------------------------------------

TEST(cards_catalog_fold_plain_ascii) {
  CHECK(fold("Hello, World! ~") == "Hello, World! ~");
  CHECK(fold("") == "");
}

TEST(cards_catalog_fold_punctuation) {
  CHECK(fold("\xE2\x80\x98" "a" "\xE2\x80\x99 " "b\xE2\x80\xB2") == "'a' b'");
  CHECK(fold("\xE2\x80\x9C" "a" "\xE2\x80\x9D \xC2\xAB" "b" "\xC2\xBB") == "\"a\" \"b\"");
  CHECK(fold("a\xE2\x80\x93" "b\xE2\x80\x94" "c\xE2\x88\x92" "d\xE2\x80\x91" "e") == "a-b-c-d-e");
  CHECK(fold("wait\xE2\x80\xA6") == "wait...");
  CHECK(fold("a\xC2\xA0" "b\xE2\x80\x83" "c") == "a b c");
  CHECK(fold("\xE2\x80\xA2 x \xC2\xB7") == "* x *");
  CHECK(fold("2\xC3\x97" "3") == "2x3");
  CHECK(fold("a \xE2\x86\x92 b \xE2\x86\x90 c") == "a -> b <- c");
  CHECK(fold("\xC2\xA9 \xE2\x84\xA2") == "(c) (tm)");
  CHECK(fold("\xC2\xB5" "F 90\xC2\xB0") == "uF 90deg");
  // Zero-width characters vanish rather than leave a space.
  CHECK(fold("a\xE2\x80\x8B" "b") == "ab");
}

TEST(cards_catalog_fold_letters) {
  CHECK(fold("caf\xC3\xA9 \xC3\xBC\xC3\xB8\xC3\x9F\xC3\xA6\xC3\x85\xC3\xB1") == "cafe uossaeAn");
  CHECK(fold("\xC5\x81" "\xC3\xB3" "d\xC5\xBA") == "Lodz");
  CHECK(fold("\xC5\x92uvre \xC4\x8C" "esk\xC3\xBD") == "OEuvre Cesky");
  CHECK(fold("\xC3\x9E\xC3\xBE\xC3\x90\xC3\xB0") == "THthDd");
}

TEST(cards_catalog_fold_unknown_and_invalid) {
  CHECK(fold("a\xF0\x9F\x98\x80" "b") == "a?b");               // an emoji is one ?
  CHECK(fold("\xE6\x97\xA5\xE6\x9C\xAC") == "??");              // two code points
  CHECK(fold("a\xFF\xFE" "b") == "a??b");
  CHECK(fold("a\xE2\x82") == "a?");                              // cut short: one ?
  CHECK(fold("a\xE2\x82" "bc") == "a?bc");                       // and the next byte is kept
  CHECK(fold("\xED\xA0\x80") == "?");                            // a surrogate encoded in UTF-8
  CHECK(fold("\xF4\x90\x80\x80") == "?");                        // past U+10FFFF
  CHECK(fold("\x80") == "?");
}

TEST(cards_catalog_fold_spaces_and_controls) {
  CHECK(fold("a\tb\x01" "c\x7F" "d") == "a b c d");
  CHECK(fold("  a   b  ") == "a b");
  CHECK(fold("a\nb") == "a b");
  CHECK(fold("a \r\n \t b") == "a b");
  CHECK(fold("   ") == "");
  CHECK(fold("\t\n") == "");
  CHECK(fold("a\xC2\xA0\xC2\xA0 b") == "a b");
}

TEST(cards_catalog_fold_truncation) {
  CHECK(fold("abcdef", 4) == "abc");
  CHECK(fold("abcdef", 7) == "abcdef");
  CHECK(fold("abcdef", 6) == "abcde");
  CHECK(fold("abcdef", 1) == "");
  CHECK(fold("a\xE2\x84\xA2", 4) == "a");  // "(tm)" would not fit whole
  CHECK(fold("a\xE2\x84\xA2", 6) == "a(tm)");
  CHECK(fold("ab cd", 4) == "ab");  // no dangling space
  CHECK(fold("ab cd", 5) == "ab c");
  char one[1] = {'x'};
  foldToAscii("abc", one, 1);
  CHECK(one[0] == '\0');
  foldToAscii("abc", one, 0);  // nothing at all may be written
  CHECK(one[0] == '\0');
}

TEST(cards_catalog_fold_keep_lines) {
  CHECK(fold("a\nb", 64, true) == "a\\nb");
  CHECK(fold("a \r\n b", 64, true) == "a\\nb");
  CHECK(fold("a\n\n\n\nb", 64, true) == "a\\n\\nb");
  CHECK(fold("a\n \n \r\n b", 64, true) == "a\\n\\nb");
  CHECK(fold("\n\na\n\n", 64, true) == "a");
  CHECK(fold("a b\tc", 64, true) == "a b c");
  CHECK(fold("a\nb", 64, false) == "a b");
  // The two characters of a break are never separated.
  CHECK(fold("ab\ncd", 5, true) == "ab");
  CHECK(fold("ab\ncd", 6, true) == "ab\\nc");
  CHECK(fold("ab\n\ncd", 8, true) == "ab\\n\\nc");
  CHECK(fold("ab\n\ncd", 7, true) == "ab");
  // A backslash in the text can't be mistaken for one.
  CHECK(fold("a\\nb", 64, true) == "a/nb");
  CHECK(fold("a\\nb", 64, false) == "a\\nb");
}

// ---- the index -------------------------------------------------------------------------------

TEST(cards_catalog_golden_index) {
  const std::string json =
      std::string("{\"schema\":{\"title\":\"x\"},\"cards\":[\n") +
      "{\"id\":\"alpha\",\"title\":\"Alpha Delay\",\"draft\":false,\"short_description\":\"Echoes\","
      "\"summary\":\"Line one\\nLine two\",\"metadata\":{\"status\":\"Released\",\"version\":\"1.2\","
      "\"creator\":\"A. Maker\",\"license\":\"MIT\"},\"flash\":{\"requires16mb\":false},"
      "\"uf2_downloads\":[" + download("alpha_1", kShaA) + "]},\n" +
      "{\"id\":\"beta\",\"title\":\"Beta\",\"draft\":true}]}";
  const Built b = build(json, "golden");
  CHECK(b.result.ok);
  CHECK_EQ(b.result.cards, 2);
  CHECK_EQ(b.result.firmwares, 1);
  CHECK_EQ(b.result.skipped, 0);
  const std::string want =
      "wscards-index\t1\t" + std::to_string(json.size()) + "\n" +
      "C\talpha\tAlpha Delay\tR\t1.2\t-\tA. Maker\tMIT\tEchoes\n"
      "D\tLine one\\nLine two\n"
      "U\t2\t" + kShaAlower + "\talpha_1\thttps://example.org/alpha_1.uf2\n"
      "C\tbeta\tBeta\t-\t-\td\t-\t-\t\n"
      "D\t\n"
      "E\t2\n";
  CHECK(b.index == want);
}

namespace {

std::string sampleCatalogue() {
  std::string longSummary;
  while (longSummary.size() < 3000) longSummary += "abcdef ";
  std::string c;
  c += "{\"schema\":{\"cards\":[{\"id\":\"schema-decoy\",\"title\":\"no\"}]},\"cards\":[\n";
  // 1: every field, in the usual order.
  c += "{\"id\":\"c1\",\"slug\":\"s\",\"title\":\"One\",\"draft\":false,"
       "\"short_description\":\"First card\",\"summary\":\"Para one\\n\\nPara  two\","
       "\"metadata\":{\"creator\":\"Ann\",\"version\":\"0.7.1\",\"status\":\"Beta\","
       "\"license\":\"GPL-3.0\",\"contact\":{\"title\":\"decoy\",\"id\":\"decoy\"}},"
       "\"flash\":{\"sizes\":[\"2mb\"],\"requires16mb\":false},"
       "\"uf2_downloads\":[" + download("one", kShaB, ",\"rel\":\"x\"") + "]},\n";
  // 2: keys shuffled, two firmwares, one of them 16 MB.
  c += "{\"uf2_downloads\":[" +
       download("two_small", kShaB, ",\"flash_size\":\"2mb\"") + "," +
       download("two_big", kShaC, ",\"flash_size\":\"16mb\"") + "],"
       "\"metadata\":{\"license\":\"MIT\",\"status\":\"WIP\"},"
       "\"flash\":{\"requires16mb\":true},\"summary\":\"S2\",\"title\":\"Two\","
       "\"short_description\":\"Second\",\"id\":\"c2\",\"draft\":false},\n";
  // 3: no downloads, draft, no metadata.
  c += "{\"id\":\"c3\",\"title\":\"Three\",\"draft\":true,\"summary\":\"S3\"},\n";
  // 4: decoys in ignored objects, and downloads that must be skipped.
  c += "{\"id\":\"c4\",\"title\":\"Four\",\"panel\":{\"title\":\"DECOY\",\"id\":\"decoyid\","
       "\"name\":\"decoyname\",\"sha256\":\"decoysha\",\"summary\":\"decoy\","
       "\"metadata\":{\"status\":\"Released\"},\"uf2_downloads\":[" + download("d", kShaB) + "]},"
       "\"web\":{\"title\":\"DECOY\",\"uf2_downloads\":[" + download("w", kShaB) + "],"
       "\"flash\":{\"requires16mb\":true},\"draft\":true},"
       "\"downloads\":[" + download("old", kShaB) + "],\"metadata\":{\"status\":\"Released\","
       "\"extra\":{\"status\":\"WIP\",\"version\":\"9\"}},\"uf2_downloads\":["
       + download("short", "abc") + ","
       "{\"name\":\"plain\",\"url\":\"http://example.org/p.uf2\",\"sha256\":\"" + kShaB + "\"},"
       "{\"name\":\"nourl\",\"sha256\":\"" + kShaB + "\"},"
       "{\"name\":\"nosha\",\"url\":\"https://example.org/n.uf2\"},"
       + download("good", kShaC) + "]},\n";
  // 5: five good downloads, non-ASCII text, a tab and a newline in the title, a long summary.
  c += "{\"id\":\"c5\",\"title\":\"Fiv\\u00e9\\ttab\\nline \\u2013 \\ud83d\\ude00\","
       "\"short_description\":\"Caf\\u00e9 \\u201cquoted\\u201d\",\"summary\":\"" + longSummary +
       "\",\"metadata\":{\"creator\":\"J\\u00fcrgen \\u00d8stby\",\"status\":\"Alpha\"},"
       "\"uf2_downloads\":[" + download("f1", kShaB) + "," + download("f2", kShaB) + "," +
       download("f3", kShaB) + "," + download("f4", kShaB) + "," + download("f5", kShaB) + "]}\n";
  c += "]}";
  return c;
}

}  // namespace

TEST(cards_catalog_round_trip) {
  const std::string json = sampleCatalogue();
  const std::string jsonPath = path("rt.json");
  const std::string indexPath = path("rt.txt");
  writeFile(jsonPath, json);
  const CatalogBuild r = buildCatalogIndex(jsonPath.c_str(), indexPath.c_str());
  CHECK(r.ok);
  CHECK_EQ(r.cards, 5);
  CHECK_EQ(r.firmwares, 1 + 2 + 0 + 1 + 4);
  CHECK_EQ(r.skipped, 4 + 1);  // four bad ones on card 4, a fifth good one on card 5

  CatalogIndex index;
  CHECK(index.open(indexPath.c_str()));
  CHECK(index.isOpen());
  CHECK_EQ(index.count(), 5);
  CHECK_EQ(index.catalogBytes(), json.size());
  CHECK(index.entry(-1) == nullptr);
  CHECK(index.entry(5) == nullptr);

  CHECK(std::strcmp(index.entry(0)->title, "One") == 0);
  CHECK(index.entry(0)->status == 'B');
  CHECK(!index.entry(0)->draft && !index.entry(0)->needs16mb);
  CHECK_EQ(index.entry(0)->firmwares, 1);
  CHECK(index.entry(1)->status == 'W');
  CHECK(index.entry(1)->needs16mb);
  CHECK_EQ(index.entry(1)->firmwares, 2);
  CHECK(index.entry(2)->draft);
  CHECK(index.entry(2)->status == '-');
  CHECK_EQ(index.entry(2)->firmwares, 0);
  CHECK(std::strcmp(index.entry(3)->title, "Four") == 0);
  CHECK(index.entry(3)->status == 'R');
  CHECK(!index.entry(3)->draft && !index.entry(3)->needs16mb);
  CHECK_EQ(index.entry(3)->firmwares, 1);
  CHECK_EQ(index.entry(4)->firmwares, 4);
  CHECK(std::strcmp(index.entry(4)->title, "Five tab line - ?") == 0);
  CHECK(index.entry(4)->offset > index.entry(3)->offset);

  std::unique_ptr<CardDetail> d(new CardDetail);
  CHECK(index.read(0, *d));
  CHECK(std::strcmp(d->id, "c1") == 0);
  CHECK(std::strcmp(d->title, "One") == 0);
  CHECK(std::strcmp(d->version, "0.7.1") == 0);
  CHECK(std::strcmp(d->creator, "Ann") == 0);
  CHECK(std::strcmp(d->license, "GPL-3.0") == 0);
  CHECK(std::strcmp(d->shortDescription, "First card") == 0);
  CHECK(std::strcmp(d->summary, "Para one\n\nPara two") == 0);
  CHECK(d->status == 'B');
  CHECK_EQ(d->firmwareCount, 1);
  CHECK(std::strcmp(d->firmwares[0].name, "one") == 0);
  CHECK(std::strcmp(d->firmwares[0].sha256, kShaB) == 0);
  CHECK(std::strcmp(d->firmwares[0].url, "https://example.org/one.uf2") == 0);
  CHECK(!d->firmwares[0].needs16mb);

  CHECK(index.read(1, *d));
  CHECK(std::strcmp(d->id, "c2") == 0);
  CHECK(std::strcmp(d->title, "Two") == 0);
  CHECK(std::strcmp(d->version, "") == 0);
  CHECK(std::strcmp(d->creator, "") == 0);
  CHECK(std::strcmp(d->license, "MIT") == 0);
  CHECK(std::strcmp(d->summary, "S2") == 0);
  CHECK(d->status == 'W');
  CHECK(d->needs16mb);
  CHECK_EQ(d->firmwareCount, 2);
  CHECK(std::strcmp(d->firmwares[0].name, "two_small") == 0);
  CHECK(!d->firmwares[0].needs16mb);
  CHECK(std::strcmp(d->firmwares[1].name, "two_big") == 0);
  CHECK(d->firmwares[1].needs16mb);
  CHECK(std::strcmp(d->firmwares[1].sha256, kShaC) == 0);

  CHECK(index.read(2, *d));
  CHECK(std::strcmp(d->title, "Three") == 0);
  CHECK(d->draft);
  CHECK_EQ(d->firmwareCount, 0);
  CHECK(std::strcmp(d->firmwares[0].name, "") == 0);  // nothing left over from card 2

  // None of the decoys got in: not the title, id, summary, status, flags or downloads.
  CHECK(index.read(3, *d));
  CHECK(std::strcmp(d->id, "c4") == 0);
  CHECK(std::strcmp(d->title, "Four") == 0);
  CHECK(std::strcmp(d->summary, "") == 0);
  CHECK(std::strcmp(d->version, "") == 0);
  CHECK(d->status == 'R');
  CHECK(!d->draft && !d->needs16mb);
  CHECK_EQ(d->firmwareCount, 1);
  CHECK(std::strcmp(d->firmwares[0].name, "good") == 0);
  CHECK(std::strcmp(d->firmwares[0].sha256, kShaC) == 0);

  CHECK(index.read(4, *d));
  CHECK(std::strcmp(d->title, "Five tab line - ?") == 0);
  CHECK(std::strcmp(d->shortDescription, "Cafe \"quoted\"") == 0);
  CHECK(std::strcmp(d->creator, "Jurgen Ostby") == 0);
  CHECK(d->status == '-');
  CHECK_EQ(std::strlen(d->summary), 1000);
  CHECK(std::strncmp(d->summary, "abcdef abcdef ", 14) == 0);
  CHECK_EQ(d->firmwareCount, 4);
  CHECK(std::strcmp(d->firmwares[3].name, "f4") == 0);
  CHECK(!index.read(5, *d));

  // Whatever the file held, it is plain ASCII with a line per record.
  const std::string text = readFile(indexPath);
  for (char c : text) CHECK((c >= 0x20 && c <= 0x7E) || c == '\n' || c == '\t');
  CHECK(text.find("decoy") == std::string::npos);
  CHECK(text.find("DECOY") == std::string::npos);
  CHECK(text.find("schema-decoy") == std::string::npos);
  CHECK(text.find("http://") == std::string::npos);

  CHECK(catalogIndexIsCurrent(indexPath.c_str(), static_cast<uint32_t>(json.size())));
  index.close();
  CHECK(!index.isOpen());
  CHECK_EQ(index.count(), 0);
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
}

TEST(cards_catalog_build_chunk_boundaries) {
  // The reads are 512 bytes: pad the catalogue so that text falls over a boundary at every
  // offset, and check the index never changes.
  std::string reference;
  for (int pad = 0; pad < 38; ++pad) {
    const std::string json = "{\"cards\":[{\"id\":\"x\",\"title\":\"T\\u00e9" + std::string(pad, 'p') +
                             "\",\"summary\":\"" + std::string(500, 'a') + "\\n\\u2013b\"}]}";
    const Built b = build(json, "pad");
    CHECK(b.result.ok);
    CHECK(b.index.find("T" "e" + std::string(pad, 'p')) != std::string::npos);
    CHECK(b.index.find(std::string(500, 'a') + "\\n-b\n") != std::string::npos);
  }
}

TEST(cards_catalog_build_failures_leave_the_old_index) {
  const std::string jsonPath = path("bad.json");
  const std::string indexPath = path("bad.txt");
  const std::string good = sampleCatalogue();
  const std::vector<std::string> bad = {
      good.substr(0, good.size() / 2),               // cut off
      good.substr(0, good.size() - 1),               // closing brace missing
      "{\"schema\":{},\"cardz\":[]}",                // no cards
      "{\"schema\":{\"cards\":[]}}",                 // cards in the wrong place
      "[{\"cards\":[]}]",                            // not an object at the top
      "{\"cards\":[{\"id\":\"a\"},]}",               // a syntax error
      "{\"cards\":{\"id\":\"a\"}}",                  // cards isn't an array
      "",
  };
  for (const std::string& json : bad) {
    writeFile(indexPath, "OLD");
    writeFile(jsonPath, json);
    const CatalogBuild r = buildCatalogIndex(jsonPath.c_str(), indexPath.c_str());
    CHECK(!r.ok);
    CHECK(readFile(indexPath) == "OLD");
    CHECK(!exists(indexPath + ".new"));
  }
  // A missing file, and with no old index at all.
  std::remove(indexPath.c_str());
  CHECK(!buildCatalogIndex("build/ct_nothing_here.json", indexPath.c_str()).ok);
  writeFile(jsonPath, "{\"cards\":[}");
  CHECK(!buildCatalogIndex(jsonPath.c_str(), indexPath.c_str()).ok);
  CHECK(!exists(indexPath));
  CHECK(!exists(indexPath + ".new"));
  // An index path that can't be written to.
  writeFile(jsonPath, good);
  CHECK(!buildCatalogIndex(jsonPath.c_str(), "build/no_such_folder/x.txt").ok);
  std::remove(jsonPath.c_str());
}

TEST(cards_catalog_build_replaces_the_old_index) {
  const std::string jsonPath = path("repl.json");
  const std::string indexPath = path("repl.txt");
  writeFile(indexPath, "OLD");
  writeFile(jsonPath, "{\"cards\":[{\"id\":\"a\",\"title\":\"A\"}]}");
  CHECK(buildCatalogIndex(jsonPath.c_str(), indexPath.c_str()).ok);
  CHECK(readFile(indexPath).compare(0, 14, "wscards-index\t") == 0);
  writeFile(jsonPath, "{\"cards\":[]}");  // no cards at all is a valid catalogue
  const CatalogBuild r = buildCatalogIndex(jsonPath.c_str(), indexPath.c_str());
  CHECK(r.ok);
  CHECK_EQ(r.cards, 0);
  CatalogIndex index;
  CHECK(index.open(indexPath.c_str()));
  CHECK_EQ(index.count(), 0);
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
}

TEST(cards_catalog_card_without_id_is_left_out) {
  const Built b = build("{\"cards\":[{\"title\":\"Nameless\"},{\"id\":\"\",\"title\":\"Empty\"},"
                        "{\"id\":\"k\",\"title\":\"Kept\"}]}",
                        "noid");
  CHECK(b.result.ok);
  CHECK_EQ(b.result.cards, 1);
  CHECK(b.index.find("Nameless") == std::string::npos);
  CHECK(b.index.find("Empty") == std::string::npos);
  CHECK(b.index.find("C\tk\tKept\t") != std::string::npos);
  CHECK(b.index.size() >= 4 && b.index.compare(b.index.size() - 4, 4, "E\t1\n") == 0);
}

TEST(cards_catalog_field_lengths) {
  const std::string json = "{\"cards\":[{\"id\":\"" + std::string(50, 'i') + "\",\"title\":\"" +
                           std::string(60, 't') + "\",\"short_description\":\"" +
                           std::string(300, 's') + "\",\"metadata\":{\"version\":\"" +
                           std::string(30, 'v') + "\",\"creator\":\"" + std::string(70, 'c') +
                           "\",\"license\":\"" + std::string(40, 'l') + "\"},"
                           "\"uf2_downloads\":[" + download(std::string(70, 'n').c_str(), kShaB) +
                           "]}]}";
  const std::string jsonPath = path("len.json");
  const std::string indexPath = path("len.txt");
  writeFile(jsonPath, json);
  CHECK(buildCatalogIndex(jsonPath.c_str(), indexPath.c_str()).ok);
  CatalogIndex index;
  CHECK(index.open(indexPath.c_str()));
  CardDetail* d = new CardDetail;
  CHECK(index.read(0, *d));
  CHECK_EQ(std::strlen(d->id), kCardIdLength);
  CHECK_EQ(std::strlen(d->title), kCardTitleLength);
  CHECK_EQ(std::strlen(d->shortDescription), kCardShortLength);
  CHECK_EQ(std::strlen(d->version), kCardVersionLength);
  CHECK_EQ(std::strlen(d->creator), kCardCreatorLength);
  CHECK_EQ(std::strlen(d->license), kCardLicenseLength);
  CHECK_EQ(std::strlen(d->firmwares[0].name), kFirmwareNameLength);
  CHECK_EQ(std::strlen(index.entry(0)->title), CardEntry::kTitleLength);
  delete d;
  index.close();
  // A URL that is too long leaves the firmware out.
  const std::string longUrl = "https://example.org/" + std::string(250, 'u');
  const Built b = build("{\"cards\":[{\"id\":\"a\",\"uf2_downloads\":[{\"name\":\"n\",\"url\":\"" +
                            longUrl + "\",\"sha256\":\"" + kShaB + "\"}]}]}",
                        "longurl");
  CHECK(b.result.ok);
  CHECK_EQ(b.result.firmwares, 0);
  CHECK_EQ(b.result.skipped, 1);
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
}

namespace {

const char* kIndexSha = "3333333333333333333333333333333333333333333333333333333333333333";

std::string tinyIndex(const std::string& header = "wscards-index\t1\t100\n",
                      const std::string& extra = "", const std::string& trailer = "E\t1\n") {
  return header + "C\ta\tTitle\tR\t1\t-\tc\tl\tsh\n" + extra + "D\tx\\ny\n" + "U\t16\t" + kIndexSha +
         "\tn\thttps://x/y\n" + trailer;
}

bool opens(const std::string& text, CatalogIndex& index) {
  const std::string file = path("open.txt");
  writeFile(file, text);
  const bool ok = index.open(file.c_str());
  std::remove(file.c_str());
  return ok;
}

}  // namespace

TEST(cards_catalog_open_checks) {
  CatalogIndex index;
  CHECK(opens(tinyIndex(), index));
  CHECK_EQ(index.count(), 1);
  CHECK_EQ(index.catalogBytes(), 100);
  index.close();
  CHECK(!opens(tinyIndex("wscards-index\t1\t100\n", "", ""), index));            // no trailer
  CHECK(!index.isOpen());
  CHECK_EQ(index.count(), 0);
  CHECK(!opens(tinyIndex("wscards-index\t2\t100\n"), index));                    // version
  CHECK(!opens(tinyIndex("wscards-index\t1\n"), index));                         // no size
  CHECK(!opens(tinyIndex("otherthing\t1\t100\n"), index));                       // magic
  CHECK(!opens(tinyIndex("wscards-index\t1\t100\n", "", "E\t2\n"), index));      // count
  CHECK(!opens(tinyIndex("wscards-index\t1\t100\n", "", "E\t0\n"), index));
  CHECK(!opens(tinyIndex("wscards-index\t1\t100\n", "", "E\tx\n"), index));
  CHECK(!opens("", index));
  CHECK(!opens("wscards-index\t1\t100\n", index));
  CHECK(!opens("U\t2\tsha\tn\tu\nE\t0\n", index));
  CHECK(!opens("wscards-index\t1\t100\nU\t2\tsha\tn\tu\nE\t0\n", index));         // U before C
  CHECK(!opens("wscards-index\t1\t100\nC\ta\tshort\nE\t1\n", index));            // short C line
  CHECK(!index.open("build/ct_not_there.txt"));
  // The E line is the last: more after it is not an index this wrote.
  CHECK(!opens(tinyIndex("wscards-index\t1\t100\n", "", "E\t1\nC\tb\n"), index));
  // Unknown line types are passed over, and so is a line too long to be one of ours.
  CHECK(opens(tinyIndex("wscards-index\t1\t100\n", "Z\tfuture\tthing\n"), index));
  CHECK_EQ(index.count(), 1);
  CHECK(opens(tinyIndex("wscards-index\t1\t100\n", "D\t" + std::string(5000, 'q') + "\n"), index));
  CHECK_EQ(index.count(), 1);
  CardDetail* d = new CardDetail;
  CHECK(index.read(0, *d));
  CHECK(std::strcmp(d->summary, "x\ny") == 0);  // the long line was skipped, this one kept
  CHECK_EQ(d->firmwareCount, 1);
  CHECK(d->firmwares[0].needs16mb);
  CHECK(std::strcmp(d->version, "1") == 0);
  delete d;
  // Windows line endings are tolerated.
  std::string crlf = tinyIndex();
  for (size_t i = crlf.size(); i-- > 0;) {
    if (crlf[i] == '\n') crlf.insert(i, "\r");
  }
  CHECK(opens(crlf, index));
}

TEST(cards_catalog_index_is_current) {
  const std::string file = path("cur.txt");
  writeFile(file, tinyIndex());
  CHECK(catalogIndexIsCurrent(file.c_str(), 100));
  CHECK(!catalogIndexIsCurrent(file.c_str(), 101));
  CHECK(!catalogIndexIsCurrent("build/ct_not_there.txt", 100));
  writeFile(file, tinyIndex("wscards-index\t2\t100\n"));
  CHECK(!catalogIndexIsCurrent(file.c_str(), 100));
  writeFile(file, tinyIndex("wscards-index\t1\t100\n", "", ""));  // cut off before the E line
  CHECK(!catalogIndexIsCurrent(file.c_str(), 100));
  writeFile(file, "wscards-index\t1\t100\n");
  CHECK(!catalogIndexIsCurrent(file.c_str(), 100));
  writeFile(file, "wscards-index\t1\t100\nE\t0\n");  // a whole index of nothing
  CHECK(catalogIndexIsCurrent(file.c_str(), 100));
  writeFile(file, "");
  CHECK(!catalogIndexIsCurrent(file.c_str(), 0));
  std::remove(file.c_str());
}

TEST(cards_catalog_more_cards_than_the_limit) {
  const int total = CatalogIndex::kMaxCards + 50;
  std::string json = "{\"cards\":[";
  for (int i = 0; i < total; ++i) {
    if (i) json += ",";
    json += "{\"id\":\"id" + std::to_string(i) + "\",\"title\":\"Card " + std::to_string(i) +
            "\",\"uf2_downloads\":[" + download("f", kShaB) + "]}";
  }
  json += "]}";
  const std::string jsonPath = path("many.json");
  const std::string indexPath = path("many.txt");
  writeFile(jsonPath, json);
  const CatalogBuild r = buildCatalogIndex(jsonPath.c_str(), indexPath.c_str());
  CHECK(r.ok);
  CHECK_EQ(r.cards, total);
  CatalogIndex index;
  CHECK(index.open(indexPath.c_str()));
  CHECK_EQ(index.count(), CatalogIndex::kMaxCards);
  CHECK(std::strcmp(index.entry(CatalogIndex::kMaxCards - 1)->title, "Card 399") == 0);
  CHECK(index.entry(CatalogIndex::kMaxCards) == nullptr);
  CHECK_EQ(index.entry(CatalogIndex::kMaxCards - 1)->firmwares, 1);
  CardDetail* d = new CardDetail;
  CHECK(index.read(CatalogIndex::kMaxCards - 1, *d));
  CHECK(std::strcmp(d->id, "id399") == 0);
  CHECK(std::strcmp(d->firmwares[0].name, "f") == 0);
  delete d;
  CHECK(catalogIndexIsCurrent(indexPath.c_str(), static_cast<uint32_t>(json.size())));
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
}

namespace {
struct Progress {
  int calls = 0;
  uint32_t last = 0;
  uint32_t total = 0;
};
void onProgress(uint32_t done, uint32_t total, void* context) {
  Progress* p = static_cast<Progress*>(context);
  ++p->calls;
  p->last = done;
  p->total = total;
}
}  // namespace

TEST(cards_catalog_progress) {
  std::string json = "{\"cards\":[";
  for (int i = 0; i < 3000; ++i) {
    if (i) json += ",";
    json += "{\"id\":\"i" + std::to_string(i) + "\",\"title\":\"T\",\"panel\":{\"d\":\"" +
            std::string(40, 'x') + "\"}}";
  }
  json += "]}";
  const std::string jsonPath = path("prog.json");
  const std::string indexPath = path("prog.txt");
  writeFile(jsonPath, json);
  Progress p;
  CHECK(buildCatalogIndex(jsonPath.c_str(), indexPath.c_str(), onProgress, &p).ok);
  CHECK(json.size() > 130000);
  CHECK(p.calls >= 2);
  CHECK(p.calls <= static_cast<int>(json.size() / 65536) + 1);
  CHECK_EQ(p.last, json.size());  // the last call says it is done
  CHECK_EQ(p.total, json.size());
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
}

TEST(cards_catalog_firmware_path) {
  char out[160];
  CHECK(firmwarePath("/sd", kShaAlower, out, sizeof(out)));
  CHECK(std::string(out) == std::string("/sd/wscards/uf2/") + kShaAlower + ".uf2");
  CHECK(firmwarePath("/sd", kShaA, out, sizeof(out)));  // upper case hex is hex
  CHECK(!firmwarePath("/sd", "abc", out, sizeof(out)));
  CHECK(!firmwarePath("/sd", (std::string(63, 'a') + "g").c_str(), out, sizeof(out)));
  CHECK(!firmwarePath("/sd", (std::string(65, 'a')).c_str(), out, sizeof(out)));
  CHECK(!firmwarePath("/sd", kShaAlower, out, 40));  // doesn't fit
  CHECK(!firmwarePath("/sd", kShaAlower, out, 0));
  const int exact = static_cast<int>(std::strlen("/sd/wscards/uf2/") + 64 + 4) + 1;
  CHECK(firmwarePath("/sd", kShaAlower, out, exact));
  CHECK(!firmwarePath("/sd", kShaAlower, out, exact - 1));
}

TEST(cards_catalog_real_catalogue) {
  const char* real = std::getenv("WSCARDS_REAL_CATALOG");
  if (!real || !*real) {
    std::printf("  (skipped: WSCARDS_REAL_CATALOG not set)\n");
    return;
  }
  const std::string indexPath = path("real.txt");
  const auto t0 = std::chrono::steady_clock::now();
  const CatalogBuild r = buildCatalogIndex(real, indexPath.c_str());
  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  CHECK(r.ok);
  const std::string text = readFile(indexPath);
  std::printf("  real catalogue: %d cards, %d firmwares, %d skipped, index %zu bytes, %.1f ms\n",
              r.cards, r.firmwares, r.skipped, text.size(), ms);
  CHECK(r.cards > 100);
  for (char c : text) CHECK((c >= 0x20 && c <= 0x7E) || c == '\n' || c == '\t');

  CatalogIndex index;
  CHECK(index.open(indexPath.c_str()));
  CHECK_EQ(index.count(), r.cards);
  CardDetail* d = new CardDetail;
  int firmwares = 0;
  for (int i = 0; i < index.count(); ++i) {
    CHECK(index.entry(i)->title[0] != '\0');
    CHECK(index.read(i, *d));
    CHECK(d->id[0] != '\0');
    CHECK(d->title[0] != '\0');
    CHECK_EQ(d->firmwareCount, index.entry(i)->firmwares);
    for (int f = 0; f < d->firmwareCount; ++f) {
      ++firmwares;
      CHECK_EQ(std::strlen(d->firmwares[f].sha256), 64);
      CHECK(std::strncmp(d->firmwares[f].url, "https://", 8) == 0);
      CHECK(d->firmwares[f].name[0] != '\0');
    }
    for (const char* s : {d->id, d->title, d->version, d->creator, d->license,
                          d->shortDescription}) {
      for (; *s; ++s) CHECK(*s >= 0x20 && *s <= 0x7E);
    }
    for (const char* s = d->summary; *s; ++s) CHECK((*s >= 0x20 && *s <= 0x7E) || *s == '\n');
  }
  CHECK_EQ(firmwares, r.firmwares);
  delete d;
  index.close();
  struct stat info;
  if (stat(real, &info) == 0) {
    CHECK(catalogIndexIsCurrent(indexPath.c_str(), static_cast<uint32_t>(info.st_size)));
  }
  std::remove(indexPath.c_str());
}
