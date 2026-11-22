#pragma once
#include <cstring>
#include <string>
#include <vector>

#include "ui/keys.h"

// Turns a line like "tab down down enter fn+` y" into key presses, for the renderer and
// tests. Words: up down left right enter back tab stab (Shift+Tab) inc dec binc bdec
// (Shift+Inc or Dec) senter (Shift+Enter) del space; "fn+c" for Fn with a key; any single
// character for itself.
inline std::vector<ui::RawKey> parseKeys(const char* script) {
  std::vector<ui::RawKey> keys;
  std::string word;
  auto flush = [&]() {
    if (word.empty()) return;
    ui::RawKey k;
    if (word == "up") {
      k.key = ';';
    } else if (word == "down") {
      k.key = '.';
    } else if (word == "left") {
      k.key = ',';
    } else if (word == "right") {
      k.key = '/';
    } else if (word == "enter") {
      k.key = ui::kKeyEnter;
    } else if (word == "back") {
      k.key = '`';
    } else if (word == "senter") {
      k.key = ui::kKeyEnter;
      k.shift = true;
    } else if (word == "tab") {
      k.key = ui::kKeyTab;
    } else if (word == "stab") {
      k.key = ui::kKeyTab;
      k.shift = true;
    } else if (word == "inc") {
      k.key = '=';
    } else if (word == "dec") {
      k.key = '-';
    } else if (word == "binc") {
      k.key = '=';
      k.shift = true;
    } else if (word == "bdec") {
      k.key = '-';
      k.shift = true;
    } else if (word == "del") {
      k.key = ui::kKeyDelete;
    } else if (word == "space") {
      k.key = ' ';
    } else if (word.rfind("fn+", 0) == 0 && word.size() == 4) {
      k.key = word[3];
      k.fn = true;
    } else {
      k.key = word[0];
    }
    keys.push_back(k);
    word.clear();
  };
  for (const char* p = script; *p; ++p) {
    if (*p == ' ') {
      flush();
    } else {
      word += *p;
    }
  }
  flush();
  return keys;
}
