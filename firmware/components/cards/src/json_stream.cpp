#include "cards/json_stream.h"

#include <cstring>

namespace cards {

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool isNumberChar(char c) {
  return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E';
}

}  // namespace

bool JsonStream::inObject() const {
  return depth_ > 0 && ((objects_ >> (depth_ - 1)) & 1u) != 0;
}

void JsonStream::flush() {
  if (pieceLength_ > 0) {
    sink_.onText(piece_, pieceLength_);
    pieceLength_ = 0;
  }
}

void JsonStream::emit(char c) {
  if (stringIsKey_) {
    // A key longer than the buffer is cut; the rest is read and dropped.
    if (keyLength_ < kKeyLength) key_[keyLength_++] = c;
    return;
  }
  if (pieceLength_ >= kPieceBytes) flush();
  piece_[pieceLength_++] = c;
}

void JsonStream::emitCodePoint(uint32_t code) {
  char bytes[4];
  int n;
  if (code < 0x80) {
    bytes[0] = static_cast<char>(code);
    n = 1;
  } else if (code < 0x800) {
    bytes[0] = static_cast<char>(0xC0 | (code >> 6));
    bytes[1] = static_cast<char>(0x80 | (code & 0x3F));
    n = 2;
  } else if (code < 0x10000) {
    bytes[0] = static_cast<char>(0xE0 | (code >> 12));
    bytes[1] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    bytes[2] = static_cast<char>(0x80 | (code & 0x3F));
    n = 3;
  } else {
    bytes[0] = static_cast<char>(0xF0 | (code >> 18));
    bytes[1] = static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    bytes[2] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    bytes[3] = static_cast<char>(0x80 | (code & 0x3F));
    n = 4;
  }
  // Keeps a sequence made here whole within one piece.
  if (!stringIsKey_ && pieceLength_ + n > kPieceBytes) flush();
  for (int i = 0; i < n; ++i) emit(bytes[i]);
}

void JsonStream::beginValue(JsonType type) {
  sink_.onBegin(type, depth_, keyReady_ ? key_ : "");
  keyReady_ = false;
}

void JsonStream::endValue(JsonType type) {
  if (type == JsonType::Object || type == JsonType::Array) --depth_;
  sink_.onEnd(type, depth_);
  state_ = depth_ == 0 ? State::Done : State::CommaOrEnd;
}

bool JsonStream::step(char c) {
  switch (state_) {
    case State::Value:
    case State::ValueOrEnd: {
      if (isSpace(c)) return true;
      if (c == ']' && state_ == State::ValueOrEnd) {
        endValue(JsonType::Array);
        return true;
      }
      if (c == '{' || c == '[') {
        if (depth_ >= kMaxDepth) return false;
        const bool object = c == '{';
        beginValue(object ? JsonType::Object : JsonType::Array);
        if (object) {
          objects_ |= 1u << depth_;
        } else {
          objects_ &= ~(1u << depth_);
        }
        ++depth_;
        state_ = object ? State::KeyOrEnd : State::ValueOrEnd;
        return true;
      }
      if (c == '"') {
        beginValue(JsonType::String);
        stringIsKey_ = false;
        pieceLength_ = 0;
        state_ = State::InString;
        return true;
      }
      if (c == 't' || c == 'f') {
        literalType_ = JsonType::Bool;
      } else if (c == 'n') {
        literalType_ = JsonType::Null;
      } else if (c == '-' || (c >= '0' && c <= '9')) {
        literalType_ = JsonType::Number;
      } else {
        return false;
      }
      beginValue(literalType_);
      pieceLength_ = 0;
      emit(c);
      state_ = State::InLiteral;
      return true;
    }
    case State::KeyOrEnd:
    case State::Key:
      if (isSpace(c)) return true;
      if (c == '}' && state_ == State::KeyOrEnd) {
        endValue(JsonType::Object);
        return true;
      }
      if (c != '"') return false;
      stringIsKey_ = true;
      keyLength_ = 0;
      keyReady_ = false;
      state_ = State::InString;
      return true;
    case State::Colon:
      if (isSpace(c)) return true;
      if (c != ':') return false;
      state_ = State::Value;
      return true;
    case State::CommaOrEnd:
      if (isSpace(c)) return true;
      if (c == ',') {
        state_ = inObject() ? State::Key : State::Value;
        return true;
      }
      if (c == '}' && inObject()) {
        endValue(JsonType::Object);
        return true;
      }
      if (c == ']' && !inObject()) {
        endValue(JsonType::Array);
        return true;
      }
      return false;
    case State::InString:
      if (c == '"') {
        if (highSurrogate_ != 0) return false;
        if (stringIsKey_) {
          key_[keyLength_] = '\0';
          keyReady_ = true;
          stringIsKey_ = false;
          state_ = State::Colon;
        } else {
          flush();
          endValue(JsonType::String);
        }
        return true;
      }
      // After a high surrogate only the escape of its partner may follow.
      if (highSurrogate_ != 0 && c != '\\') return false;
      if (c == '\\') {
        state_ = State::InEscape;
        return true;
      }
      if (static_cast<unsigned char>(c) < 0x20) return false;
      emit(c);
      return true;
    case State::InEscape: {
      if (highSurrogate_ != 0 && c != 'u') return false;
      char out = 0;
      switch (c) {
        case '"': out = '"'; break;
        case '\\': out = '\\'; break;
        case '/': out = '/'; break;
        case 'b': out = '\b'; break;
        case 'f': out = '\f'; break;
        case 'n': out = '\n'; break;
        case 'r': out = '\r'; break;
        case 't': out = '\t'; break;
        case 'u':
          unicode_ = 0;
          unicodeDigits_ = 0;
          state_ = State::InUnicode;
          return true;
        default: return false;
      }
      emit(out);
      state_ = State::InString;
      return true;
    }
    case State::InUnicode: {
      const int digit = hexValue(c);
      if (digit < 0) return false;
      unicode_ = (unicode_ << 4) | static_cast<uint32_t>(digit);
      if (++unicodeDigits_ < 4) return true;
      state_ = State::InString;
      if (highSurrogate_ != 0) {
        if (unicode_ < 0xDC00 || unicode_ > 0xDFFF) return false;
        emitCodePoint(0x10000 + ((highSurrogate_ - 0xD800) << 10) + (unicode_ - 0xDC00));
        highSurrogate_ = 0;
      } else if (unicode_ >= 0xD800 && unicode_ <= 0xDBFF) {
        highSurrogate_ = unicode_;
      } else if (unicode_ >= 0xDC00 && unicode_ <= 0xDFFF) {
        return false;
      } else {
        emitCodePoint(unicode_);
      }
      return true;
    }
    case State::InLiteral: {
      if (literalType_ == JsonType::Number) {
        if (isNumberChar(c)) {
          emit(c);
          return true;
        }
      } else if (c >= 'a' && c <= 'z') {
        // true, false and null are held whole (five letters at most) and checked at the end.
        if (pieceLength_ >= 5) return false;
        piece_[pieceLength_++] = c;
        return true;
      }
      if (!isSpace(c) && c != ',' && c != ']' && c != '}') return false;
      if (literalType_ != JsonType::Number) {
        const bool good = (pieceLength_ == 4 && std::memcmp(piece_, "true", 4) == 0 &&
                           literalType_ == JsonType::Bool) ||
                          (pieceLength_ == 5 && std::memcmp(piece_, "false", 5) == 0 &&
                           literalType_ == JsonType::Bool) ||
                          (pieceLength_ == 4 && std::memcmp(piece_, "null", 4) == 0 &&
                           literalType_ == JsonType::Null);
        if (!good) return false;
      }
      flush();
      endValue(literalType_);
      // The delimiter belongs to whatever comes next.
      return step(c);
    }
    case State::Done:
      return isSpace(c);
  }
  return false;
}

bool JsonStream::feed(const char* data, int length) {
  if (failed_) return false;
  for (int i = 0; i < length; ++i) {
    if (!step(data[i])) {
      failed_ = true;
      return false;
    }
  }
  return true;
}

bool JsonStream::finish() {
  if (failed_) return false;
  // A number at the very end has no delimiter to close it.
  if (state_ == State::InLiteral && depth_ == 0) {
    if (!step(' ')) {
      failed_ = true;
      return false;
    }
  }
  return state_ == State::Done;
}

}  // namespace cards
