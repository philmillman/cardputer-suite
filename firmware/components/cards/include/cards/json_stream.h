#pragma once
#include <cstdint>

namespace cards {

enum class JsonType : uint8_t { Object, Array, String, Number, Bool, Null };

// Told about each value as the parser comes to it. Every value gets a begin and an end;
// a string's or number's text arrives in between, in pieces, so a long one never has to
// be held whole.
class JsonSink {
 public:
  virtual ~JsonSink() = default;
  // `depth` is 0 for the outermost value, 1 for what's inside it, and so on. `key` is the
  // member's name when the value sits in an object, cut to JsonStream::kKeyLength, and ""
  // in an array or at the top.
  virtual void onBegin(JsonType type, int depth, const char* key) = 0;
  // A piece of a string, with its escapes already turned into UTF-8, or of a number or
  // true/false as written. Not terminated.
  virtual void onText(const char* text, int length) = 0;
  virtual void onEnd(JsonType type, int depth) = 0;
};

// A JSON parser that is fed bytes as they come and keeps a few hundred bytes of state,
// for reading a catalogue of several megabytes on a chip with none to spare. It checks
// structure as far as it needs to follow it; it isn't a validator.
class JsonStream {
 public:
  static constexpr int kMaxDepth = 32;
  static constexpr int kKeyLength = 31;
  static constexpr int kPieceBytes = 64;

  explicit JsonStream(JsonSink& sink) : sink_(sink) {}

  // Feeds the next bytes. False once the text has gone wrong (bad syntax, or nested deeper
  // than kMaxDepth); after that everything is ignored.
  bool feed(const char* data, int length);
  // Call after the last byte. True when exactly one whole value was read.
  bool finish();
  bool failed() const { return failed_; }

 private:
  enum class State : uint8_t {
    Value,       // a value is due
    ValueOrEnd,  // a value, or the ] of an empty array
    KeyOrEnd,    // a key, or the } of an empty object
    Key,         // a key is due
    Colon,
    CommaOrEnd,
    InString,
    InEscape,
    InUnicode,
    InLiteral,  // a number, true, false or null
    Done,
  };

  bool step(char c);
  void beginValue(JsonType type);
  void endValue(JsonType type);
  void emit(char c);
  void emitCodePoint(uint32_t code);
  void flush();
  bool inObject() const;

  JsonSink& sink_;
  State state_ = State::Value;
  bool failed_ = false;
  int depth_ = 0;             // how many containers are open
  uint32_t objects_ = 0;      // bit n set when the container at depth n is an object
  bool stringIsKey_ = false;
  bool keyReady_ = false;     // key_ names the value that's due
  char key_[kKeyLength + 1] = "";
  int keyLength_ = 0;
  char piece_[kPieceBytes];
  int pieceLength_ = 0;
  JsonType literalType_ = JsonType::Null;
  uint32_t unicode_ = 0;
  int unicodeDigits_ = 0;
  uint32_t highSurrogate_ = 0;
};

}  // namespace cards
