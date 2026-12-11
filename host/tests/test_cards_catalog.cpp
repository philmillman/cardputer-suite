#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "cards/catalog.h"
#include "cards/json_stream.h"
#include "cards/panel.h"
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
      "\"creator\":\"A. Maker\",\"license\":\"MIT\",\"updated\":\"2026-11-02\"},\"flash\":{\"requires16mb\":false},"
      "\"uf2_downloads\":[" + download("alpha_1", kShaA) + "]},\n" +
      "{\"id\":\"beta\",\"title\":\"Beta\",\"draft\":true}]}";
  const Built b = build(json, "golden");
  CHECK(b.result.ok);
  CHECK_EQ(b.result.cards, 2);
  CHECK_EQ(b.result.firmwares, 1);
  CHECK_EQ(b.result.skipped, 0);
  const std::string want =
      "wscards-index\t3\t" + std::to_string(json.size()) + "\n" +
      "C\talpha\tAlpha Delay\tR\t1.2\t-\tA. Maker\tMIT\t2026-11-02\tEchoes\n"
      "D\tLine one\\nLine two\n"
      "U\t2\t" + kShaAlower + "\talpha_1\thttps://example.org/alpha_1.uf2\n"
      "C\tbeta\tBeta\t-\t-\td\t-\t-\t-\t\n"
      "D\t\n"
      "E\t2\n";
  CHECK(b.index == want);
}

TEST(cards_catalog_updated_date_reaches_the_list_and_the_card) {
  const std::string json =
      std::string("{\"cards\":[\n") +
      "{\"id\":\"a\",\"title\":\"A\",\"metadata\":{\"updated\":\"2026-11-02\"}},\n"
      "{\"id\":\"b\",\"title\":\"B\",\"metadata\":{\"updated\":\"2026-11-02T10:00:00Z\"}},\n"
      "{\"id\":\"c\",\"title\":\"C\",\"metadata\":{\"updated\":\"last week\"}},\n"
      "{\"id\":\"d\",\"title\":\"D\"}]}";
  const std::string jsonPath = path("upd.json");
  const std::string indexPath = path("upd.txt");
  writeFile(jsonPath, json);
  CHECK(buildCatalogIndex(jsonPath.c_str(), indexPath.c_str()).ok);
  CHECK(readFile(indexPath).find("C\tc\tC\t-\t-\t-\t-\t-\t-\t\n") != std::string::npos);
  CatalogIndex index;
  CHECK(index.open(indexPath.c_str()));
  CHECK_EQ(index.entry(0)->updated, 20261102u);
  CHECK_EQ(index.entry(1)->updated, 20261102u);
  CHECK_EQ(index.entry(2)->updated, 0u);
  CHECK_EQ(index.entry(3)->updated, 0u);
  auto detail = std::make_unique<CardDetail>();
  CHECK(index.read(1, *detail));
  CHECK(std::strcmp(detail->updated, "2026-11-02") == 0);
  CHECK(index.read(3, *detail));
  CHECK(std::strcmp(detail->updated, "") == 0);
  index.close();
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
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

std::string tinyIndex(const std::string& header = "wscards-index\t3\t100\n",
                      const std::string& extra = "", const std::string& trailer = "E\t1\n") {
  return header + "C\ta\tTitle\tR\t1\t-\tc\tl\t-\tsh\n" + extra + "D\tx\\ny\n" + "U\t16\t" + kIndexSha +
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
  CHECK(!opens(tinyIndex("wscards-index\t3\t100\n", "", ""), index));            // no trailer
  CHECK(!index.isOpen());
  CHECK_EQ(index.count(), 0);
  CHECK(!opens(tinyIndex("wscards-index\t1\t100\n"), index));                    // an older version
  CHECK(!opens(tinyIndex("wscards-index\t1\n"), index));                         // no size
  CHECK(!opens(tinyIndex("otherthing\t1\t100\n"), index));                       // magic
  CHECK(!opens(tinyIndex("wscards-index\t3\t100\n", "", "E\t2\n"), index));      // count
  CHECK(!opens(tinyIndex("wscards-index\t3\t100\n", "", "E\t0\n"), index));
  CHECK(!opens(tinyIndex("wscards-index\t3\t100\n", "", "E\tx\n"), index));
  CHECK(!opens("", index));
  CHECK(!opens("wscards-index\t3\t100\n", index));
  CHECK(!opens("U\t2\tsha\tn\tu\nE\t0\n", index));
  CHECK(!opens("wscards-index\t3\t100\nU\t2\tsha\tn\tu\nE\t0\n", index));         // U before C
  CHECK(!opens("wscards-index\t3\t100\nC\ta\tshort\nE\t1\n", index));            // short C line
  CHECK(!index.open("build/ct_not_there.txt"));
  // The E line is the last: more after it is not an index this wrote.
  CHECK(!opens(tinyIndex("wscards-index\t3\t100\n", "", "E\t1\nC\tb\n"), index));
  // Unknown line types are passed over, and so is a line too long to be one of ours.
  CHECK(opens(tinyIndex("wscards-index\t3\t100\n", "Z\tfuture\tthing\n"), index));
  CHECK_EQ(index.count(), 1);
  CHECK(opens(tinyIndex("wscards-index\t3\t100\n", "D\t" + std::string(5000, 'q') + "\n"), index));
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
  writeFile(file, tinyIndex("wscards-index\t1\t100\n"));
  CHECK(!catalogIndexIsCurrent(file.c_str(), 100));
  writeFile(file, tinyIndex("wscards-index\t3\t100\n", "", ""));  // cut off before the E line
  CHECK(!catalogIndexIsCurrent(file.c_str(), 100));
  writeFile(file, "wscards-index\t3\t100\n");
  CHECK(!catalogIndexIsCurrent(file.c_str(), 100));
  writeFile(file, "wscards-index\t3\t100\nE\t0\n");  // a whole index of nothing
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
  const std::string panelsPath = path("real_panels.txt");
  const auto t0 = std::chrono::steady_clock::now();
  const CatalogBuild r =
      buildCatalogIndex(real, indexPath.c_str(), nullptr, nullptr, panelsPath.c_str());
  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  CHECK(r.ok);
  const std::string text = readFile(indexPath);
  const std::string panelsText = readFile(panelsPath);
  std::printf("  real catalogue: %d cards, %d firmwares, %d skipped, index %zu bytes, %.1f ms\n",
              r.cards, r.firmwares, r.skipped, text.size(), ms);
  std::printf("  %d panels in %zu bytes, %d READMEs\n", r.panels, panelsText.size(), r.readmes);
  for (char c : panelsText) CHECK((c >= 0x20 && c <= 0x7E) || c == '\n' || c == '\t');
  CHECK(r.cards > 100);
  for (char c : text) CHECK((c >= 0x20 && c <= 0x7E) || c == '\n' || c == '\t');

  CatalogIndex index;
  CHECK(index.open(indexPath.c_str()));
  CHECK_EQ(index.count(), r.cards);
  CardDetail* d = new CardDetail;
  CardPanel* panel = new CardPanel;
  int firmwares = 0;
  int panels = 0;
  int readmes = 0;
  int views = 0;
  uint32_t biggest = 0;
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
    CHECK(!(d->hasPanel() && d->hasReadme()));
    if (d->hasReadme()) ++readmes;
    if (d->hasPanel()) {
      ++panels;
      if (d->panelLength > biggest) biggest = d->panelLength;
      CHECK(panel->read(panelsPath.c_str(), *d));
      views += panel->viewCount();
      const PanelItem* items[64];
      for (int v = 0; v < panel->viewCount(); ++v) {
        CHECK(panel->items(v, items, 64) < 64);
      }
    }
  }
  CHECK_EQ(firmwares, r.firmwares);
  CHECK_EQ(panels, r.panels);
  CHECK_EQ(readmes, r.readmes);
  std::printf("  %d views, biggest block %lu bytes\n", views, static_cast<unsigned long>(biggest));
  delete panel;
  delete d;
  index.close();
  struct stat info;
  if (stat(real, &info) == 0) {
    CHECK(catalogIndexIsCurrent(indexPath.c_str(), static_cast<uint32_t>(info.st_size)));
  }
  std::remove(indexPath.c_str());
  std::remove(panelsPath.c_str());
}

// ---- panels ----------------------------------------------------------------------------------

namespace {

std::string control(const char* label, const char* description, const char* type = nullptr) {
  std::string s = std::string("{\"label\":\"") + label + "\",\"description\":\"" + description +
                  "\",\"source\":\"info.yaml\"";
  if (type) s += std::string(",\"type\":\"") + type + "\"";
  return s + "}";
}

std::string led(const char* id, const char* label, const char* description) {
  return std::string("{\"id\":\"") + id + "\",\"label\":\"" + label + "\",\"description\":\"" +
         description + "\"}";
}

const char* kReadmePage =
    "https://github.com/TomWhitwell/Workshop_Computer/blob/abc123/releases/83_Origami/README.md";

std::string panelCatalogue() {
  const std::string base =
      "\"panel\":{\"controls\":{\"main\":" + control("Chaos", "Lock through chaos") +
      ",\"x\":" + control("Offset", "") + ",\"z\":" + control("Mode", "Middle does this") +
      "},\"inputs\":{\"cv_2\":" + control("Length", "Loop length", "cv") +
      ",\"audio_l\":" + control("In", "Audio in, caf\\u00e9", "audio") +
      ",\"pulse_1\":" + control("", "") + "},"
      "\"outputs\":{\"pulse_out_1\":" + control("Gate", "High on a step", "pulse") + "}},"
      "\"switch_modes\":{\"up\":\"Double length\",\"middle\":\"Unlock\",\"down\":\"\","
      "\"tap\":\"Reset\"},"
      "\"leds\":[" + led("LED1", "Beat", "Flashes on a beat") + "," +
      led("LED0", "Clock", "") + "]";
  const std::string views =
      "\"panel_views\":{\"source\":\"generated\",\"default\":\"middle\",\"items\":["
      "{\"id\":\"up\",\"name\":\"Up\",\"panel\":{\"controls\":{\"main\":" +
      control("Chaos", "Lock through chaos") + ",\"z\":" + control("Mode", "Up does this") +
      "}},\"leds\":[" + led("LED1", "Beat", "Flashes on a beat") + "],"
      "\"switch_modes\":{\"up\":\"Double length\"}},"
      "{\"id\":\"middle\",\"name\":\"Middle\",\"panel\":{\"controls\":{\"z\":" +
      control("Mode", "Middle does this") + "}},\"leds\":[]},"
      "{\"id\":\"down\",\"name\":\"Down\",\"panel\":{\"controls\":{\"x\":" +
      control("Write", "Hold to write") + "},\"outputs\":{\"cv_out_2\":" +
      control("Extra", "Only when down", "cv") + "}},\"leds\":[" + led("LED0", "Clock", "Lit") +
      "]}]}";
  std::string c = "{\"cards\":[\n";
  // 1: a panel, views after it.
  c += "{\"id\":\"p1\",\"title\":\"Panelled\"," + base + "," + views +
       ",\"readme_url\":\"" + kReadmePage + "\"},\n";
  // 2: the views come first, and one of them is a layout with no panel.
  c += "{\"panel_views\":{\"source\":\"custom\",\"default\":\"grid\",\"items\":["
       "{\"id\":\"grid\",\"name\":\"Grid\",\"content_html\":\"<p>x</p>\",\"panel\":{"
       "\"controls\":{\"y\":" + control("Volume", "Grid volume") + "}}},"
       "{\"id\":\"manager\",\"name\":\"Sample manager\",\"panel\":null},"
       "{\"id\":\"gridless\",\"name\":\"\",\"panel\":{\"controls\":{\"y\":" +
       control("Speed", "Gridless speed") + "}}}]},"
       "\"id\":\"p2\",\"title\":\"Views first\",\"panel\":{\"controls\":{\"y\":" +
       control("Volume", "Grid volume") + "}},\"leds\":[]},\n";
  // 3: nothing on its panel: the README instead.
  c += "{\"id\":\"r3\",\"title\":\"No panel\",\"panel\":{},\"switch_modes\":{\"up\":\"\","
       "\"middle\":\" \",\"down\":\"\",\"tap\":\"\"},\"leds\":[],"
       "\"readme_url\":\"" + std::string(kReadmePage) + "\"},\n";
  // 4: nothing on its panel, and a README address that isn't one.
  c += "{\"id\":\"r4\",\"title\":\"Odd README\",\"readme_url\":\"https://example.org/README.md\"},\n";
  // 5: no id, so left out, with a panel that must not be pointed at.
  c += "{\"title\":\"Nobody\",\"panel\":{\"controls\":{\"main\":" + control("Gone", "Gone") +
       "}}},\n";
  // 6: a long description, after the card that was left out.
  std::string longText;
  while (longText.size() < 1500) longText += "word ";
  c += "{\"id\":\"p6\",\"title\":\"Long\",\"panel\":{\"outputs\":{\"audio_out_r\":" +
       control("Out", longText.c_str()) + "}}}\n";
  return c + "]}";
}

struct PanelBuild {
  CatalogBuild result;
  std::string index;
  std::string panels;
  std::string indexPath;
  std::string panelsPath;
};

PanelBuild buildPanels(const std::string& json, const char* name) {
  PanelBuild b;
  const std::string jsonPath = path((std::string(name) + ".json").c_str());
  b.indexPath = path((std::string(name) + ".txt").c_str());
  b.panelsPath = path((std::string(name) + "_panels.txt").c_str());
  writeFile(jsonPath, json);
  b.result = buildCatalogIndex(jsonPath.c_str(), b.indexPath.c_str(), nullptr, nullptr,
                               b.panelsPath.c_str());
  b.index = readFile(b.indexPath);
  b.panels = readFile(b.panelsPath);
  CHECK(!exists(b.indexPath + ".new"));
  CHECK(!exists(b.panelsPath + ".new"));
  std::remove(jsonPath.c_str());
  return b;
}

std::string describe(const CardPanel& panel, int view) {
  const PanelItem* items[64];
  const int n = panel.items(view, items, 64);
  std::string s;
  for (int i = 0; i < n; ++i) {
    s += std::string(1, items[i]->section) + ":" + items[i]->key + "=" + items[i]->label + "/" +
         items[i]->description + ";";
  }
  return s;
}

}  // namespace

TEST(cards_catalog_panels_built) {
  const PanelBuild b = buildPanels(panelCatalogue(), "pan");
  CHECK(b.result.ok);
  CHECK_EQ(b.result.cards, 5);
  CHECK_EQ(b.result.panels, 3);
  CHECK_EQ(b.result.readmes, 1);
  for (char c : b.panels) CHECK((c >= 0x20 && c <= 0x7E) || c == '\n' || c == '\t');
  // The README only for the card with nothing on its panel, and as raw text.
  CHECK(b.index.find("R\thttps://raw.githubusercontent.com/TomWhitwell/Workshop_Computer/abc123/"
                     "releases/83_Origami/README.md\n") != std::string::npos);
  CHECK(b.index.find("\nR\t") == b.index.rfind("\nR\t"));
  // The card left out isn't pointed at, but its lines may stay in panels.txt.
  CHECK(b.index.find("Nobody") == std::string::npos);
  // A view's knob that says what the panel always says isn't written twice.
  CHECK(b.panels.find("K\t0\tc\tmain\t") == std::string::npos);
  CHECK(b.panels.find("K\t0\tl\tLED1\t") == std::string::npos);
  CHECK(b.panels.find("K\t0\tc\tz\t\tMode\tUp does this\n") != std::string::npos);
  CHECK(b.panels.find("K\t1\t") == std::string::npos);  // Middle is the panel as it is
  // Things that say nothing are left out, a switch position included.
  CHECK(b.panels.find("pulse_1") == std::string::npos);
  CHECK(b.panels.find("S\tdown") == std::string::npos);
  CHECK(b.panels.find("K\t-\ti\taudio_l\taudio\tIn\tAudio in, cafe\n") != std::string::npos);
  CHECK(b.panels.find("W\tmiddle\n") != std::string::npos);
  CHECK(b.panels.find("V\t2\tdown\tDown\n") != std::string::npos);
  std::remove(b.indexPath.c_str());
  std::remove(b.panelsPath.c_str());
}

TEST(cards_catalog_panels_read) {
  const PanelBuild b = buildPanels(panelCatalogue(), "panr");
  CatalogIndex index;
  CHECK(index.open(b.indexPath.c_str()));
  CHECK_EQ(index.count(), 5);
  CardDetail* d = new CardDetail;
  CardPanel panel;

  CHECK(index.read(0, *d));
  CHECK(d->hasPanel());
  CHECK(!d->hasReadme());
  CHECK(panel.read(b.panelsPath.c_str(), *d));
  CHECK_EQ(panel.viewCount(), 3);
  CHECK(std::strcmp(panel.viewName(0), "Up") == 0);
  CHECK(std::strcmp(panel.viewName(2), "Down") == 0);
  CHECK_EQ(panel.defaultView(), 1);
  // In the panel's order, whatever order the catalogue had them in.
  CHECK(describe(panel, 1) ==
        "c:main=Chaos/Lock through chaos;c:x=Offset/;c:z=Mode/Middle does this;"
        "i:audio_l=In/Audio in, cafe;i:cv_2=Length/Loop length;o:pulse_out_1=Gate/High on a step;"
        "l:LED0=Clock/;l:LED1=Beat/Flashes on a beat;");
  CHECK(describe(panel, 0).find("c:z=Mode/Up does this;") != std::string::npos);
  const std::string down = describe(panel, 2);
  CHECK(down.find("c:x=Write/Hold to write;") != std::string::npos);
  CHECK(down.find("o:pulse_out_1=Gate/High on a step;o:cv_out_2=Extra/Only when down;") ==
        std::string::npos);  // cv_out_2 goes before pulse_out_1
  CHECK(down.find("o:cv_out_2=Extra/Only when down;o:pulse_out_1=Gate/High on a step;") !=
        std::string::npos);
  CHECK(down.find("l:LED0=Clock/Lit;") != std::string::npos);
  CHECK(describe(panel, 0).find("cv_out_2") == std::string::npos);
  CHECK_EQ(panel.switchCount(), 3);
  CHECK(std::strcmp(panel.switchPosition(0), "up") == 0);
  CHECK(std::strcmp(panel.switchPosition(1), "middle") == 0);
  CHECK(std::strcmp(panel.switchPosition(2), "tap") == 0);
  CHECK(std::strcmp(panel.switchText(2), "Reset") == 0);

  // Views before the panel, a layout with no panel skipped, a view with no name.
  CHECK(index.read(1, *d));
  CHECK(panel.read(b.panelsPath.c_str(), *d));
  CHECK_EQ(panel.viewCount(), 2);
  CHECK(std::strcmp(panel.viewName(0), "Grid") == 0);
  CHECK(std::strcmp(panel.viewName(1), "gridless") == 0);
  CHECK_EQ(panel.defaultView(), 0);
  CHECK(describe(panel, 0) == "c:y=Volume/Grid volume;");
  CHECK(describe(panel, 1) == "c:y=Speed/Gridless speed;");

  // The README card.
  CHECK(index.read(2, *d));
  CHECK(!d->hasPanel());
  CHECK(d->hasReadme());
  CHECK(!panel.read(b.panelsPath.c_str(), *d));
  CHECK(!panel.loaded());
  CHECK(index.read(3, *d));
  CHECK(!d->hasPanel());
  CHECK(!d->hasReadme());

  // A long description is cut, and a card with no views has the one.
  CHECK(index.read(4, *d));
  CHECK(panel.read(b.panelsPath.c_str(), *d));
  CHECK_EQ(panel.viewCount(), 1);
  CHECK(std::strcmp(panel.viewName(0), "Panel") == 0);
  const PanelItem* items[4];
  CHECK_EQ(panel.items(0, items, 4), 1);
  CHECK_EQ(std::strlen(items[0]->description), static_cast<size_t>(kPanelTextLength) - 1);

  // A block that isn't the card's.
  CHECK(index.read(0, *d));
  std::snprintf(d->id, sizeof(d->id), "someone");
  CHECK(!panel.read(b.panelsPath.c_str(), *d));
  CHECK(index.read(0, *d));
  d->panelLength -= 1;
  CHECK(!panel.read(b.panelsPath.c_str(), *d));
  CHECK(index.read(0, *d));
  CHECK(!panel.read("build/ct_no_panels.txt", *d));
  d->panelLength = CardPanel::kMaxBytes + 1;
  CHECK(!panel.read(b.panelsPath.c_str(), *d));

  delete d;
  index.close();
  std::remove(b.indexPath.c_str());
  std::remove(b.panelsPath.c_str());
}

TEST(cards_catalog_panels_parse_checks) {
  CardPanel panel;
  const std::string block = "K\t-\tc\tmain\t\tA\tB\nZ\tfuture\nN\tc1\n";
  CHECK(panel.parse(block.data(), static_cast<uint32_t>(block.size()), "c1"));
  CHECK(describe(panel, 0) == "c:main=A/B;");
  CHECK(!panel.parse(block.data(), static_cast<uint32_t>(block.size()), "c2"));
  CHECK(!panel.parse(block.data(), static_cast<uint32_t>(block.size() - 1), "c1"));
  CHECK(!panel.parse("", 0, "c1"));
  const std::string shortK = "K\t-\tc\tmain\nK\tx\tc\tx\t\tA\tB\nN\tc1\n";
  CHECK(panel.parse(shortK.data(), static_cast<uint32_t>(shortK.size()), "c1"));
  CHECK(describe(panel, 0) == "");
}

TEST(cards_catalog_panels_without_a_panels_file) {
  const Built b = build(panelCatalogue(), "nopan");
  CHECK(b.result.ok);
  CHECK_EQ(b.result.panels, 0);
  CHECK_EQ(b.result.readmes, 1);
  CHECK(b.index.find("\nP\t") == std::string::npos);
}

TEST(cards_catalog_panels_failure_leaves_both_files) {
  const std::string jsonPath = path("panfail.json");
  const std::string indexPath = path("panfail.txt");
  const std::string panelsPath = path("panfail_panels.txt");
  writeFile(indexPath, "old index");
  writeFile(panelsPath, "old panels");
  writeFile(jsonPath, panelCatalogue().substr(0, 400));
  CHECK(!buildCatalogIndex(jsonPath.c_str(), indexPath.c_str(), nullptr, nullptr,
                           panelsPath.c_str()).ok);
  CHECK(readFile(indexPath) == "old index");
  CHECK(readFile(panelsPath) == "old panels");
  CHECK(!exists(panelsPath + ".new"));
  CHECK(!buildCatalogIndex(jsonPath.c_str(), indexPath.c_str(), nullptr, nullptr,
                           "build/no_such_folder/p.txt").ok);
  CHECK(readFile(indexPath) == "old index");
  CHECK(!exists(indexPath + ".new"));
  std::remove(jsonPath.c_str());
  std::remove(indexPath.c_str());
  std::remove(panelsPath.c_str());
}

TEST(cards_catalog_readme_url) {
  char out[300];
  CHECK(readmeRawUrl(kReadmePage, out, sizeof(out)));
  CHECK(std::strcmp(out, "https://raw.githubusercontent.com/TomWhitwell/Workshop_Computer/abc123/"
                         "releases/83_Origami/README.md") == 0);
  CHECK(readmeRawUrl("https://raw.githubusercontent.com/o/r/main/README.md", out, sizeof(out)));
  CHECK(std::strcmp(out, "https://raw.githubusercontent.com/o/r/main/README.md") == 0);
  CHECK(!readmeRawUrl("https://raw.githubusercontent.com/", out, sizeof(out)));
  CHECK(out[0] == '\0');
  CHECK(!readmeRawUrl("https://github.com/o/r/tree/main/README.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://github.com/o/r/blob/main", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://github.com/o/r/blob/main/", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://github.com/o/r/blob//README.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://github.com/o//blob/main/README.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("http://github.com/o/r/blob/main/README.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://github.com.evil.org/o/r/blob/main/README.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://example.org/README.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://github.com/o/r/blob/main/My README.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("https://github.com/o/r/blob/main/Caf\xc3\xa9.md", out, sizeof(out)));
  CHECK(!readmeRawUrl("", out, sizeof(out)));
  CHECK(!readmeRawUrl(nullptr, out, sizeof(out)));
  // Up to kFirmwareUrlLength, and no further.
  const std::string prefix = "https://raw.githubusercontent.com/o/r/m/";
  const std::string fits = prefix + std::string(kFirmwareUrlLength - prefix.size(), 'a');
  CHECK(readmeRawUrl(fits.c_str(), out, sizeof(out)));
  CHECK(!readmeRawUrl((fits + "a").c_str(), out, sizeof(out)));
  CHECK(!readmeRawUrl(kReadmePage, out, 20));
}

TEST(cards_catalog_readme_path) {
  char out[96];
  CHECK(readmePath("/sd", "83_Origami", out, sizeof(out)));
  CHECK(std::strcmp(out, "/sd/wscards/readme/83_Origami.md") == 0);
  CHECK(readmePath("/sd", "a b/c.d-e", out, sizeof(out)));
  CHECK(std::strcmp(out, "/sd/wscards/readme/a_b_c_d-e.md") == 0);
  CHECK(readmePath("/sd", std::string(40, 'x').c_str(), out, sizeof(out)));
  CHECK(std::strcmp(out, ("/sd/wscards/readme/" + std::string(31, 'x') + ".md").c_str()) == 0);
  CHECK(!readmePath("/sd", "", out, sizeof(out)));
  CHECK(!readmePath("/sd", "abc", out, 10));
}

TEST(cards_catalog_note_path) {
  char out[96];
  CHECK(notePath("/sd", "83_Origami", out, sizeof(out)));
  CHECK(std::strcmp(out, "/sd/wscards/notes/83_Origami.txt") == 0);
  CHECK(notePath("/sd", "a b/c.d-e", out, sizeof(out)));
  CHECK(std::strcmp(out, "/sd/wscards/notes/a_b_c_d-e.txt") == 0);
  CHECK(!notePath("/sd", "", out, sizeof(out)));
  CHECK(!notePath("/sd", "abc", out, 10));
}

TEST(cards_catalog_fold_plain_text_keeps_spaces_and_lines) {
  char out[64];
  bool cut = true;
  auto fold = [&](const std::string& in, int size = 64) {
    foldPlainText(in.data(), static_cast<int>(in.size()), out, size, cut);
    return std::string(out);
  };
  CHECK(fold("  two  spaces\n\n\nthree breaks ") == "  two  spaces\n\n\nthree breaks ");
  CHECK(!cut);
  // Windows line ends, tabs and other control characters.
  CHECK(fold("a\r\nb\tc\x01" "d") == "a\nb cd");
  // Accents and curly quotes to their nearest ASCII; a byte order mark goes.
  CHECK(fold("\xEF\xBB\xBF\xE2\x80\x9C" "Caf\xC3\xA9\xE2\x80\x9D") == "\"Cafe\"");
  // Backslashes stay as they are, unlike in the catalogue.
  CHECK(fold("a\\b") == "a\\b");
  // Something that isn't UTF-8.
  CHECK(fold("x\xFFy") == "x?y");
  // More than fits.
  CHECK(fold("abcdefgh", 5) == "abcd");
  CHECK(cut);
  // A NUL in the middle doesn't end it early: it's a control character.
  const std::string withNul("a\0b", 3);
  CHECK(fold(withNul) == "ab");
  CHECK_EQ(foldPlainText(nullptr, 3, out, sizeof(out), cut), 0);
  CHECK(std::strcmp(out, "") == 0);
}

TEST(cards_catalog_panel_item_names) {
  CHECK(std::strcmp(panelItemName('c', "main"), "Main") == 0);
  CHECK(std::strcmp(panelItemName('c', "z"), "Switch") == 0);
  CHECK(std::strcmp(panelItemName('i', "audio_r"), "Audio In 2") == 0);
  CHECK(std::strcmp(panelItemName('o', "pulse_out_1"), "Pulse Out 1") == 0);
  CHECK(std::strcmp(panelItemName('l', "LED5"), "LED 5") == 0);
  CHECK(std::strcmp(panelItemName('l', "LED9"), "LED9") == 0);
  CHECK(std::strcmp(panelItemName('i', "mystery"), "mystery") == 0);
}
