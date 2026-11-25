// The Cardputer simulator: runs a firmware's own app_main on a thread, with the window as
// its screen and keyboard. See host/sim/README.md.
#include <SDL.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "freertos/task.h"
#include "key_script.h"
#include "png_writer.h"
#include "sim/sim.h"
#include "ui/keys.h"

extern "C" void app_main(void);
bool simBootOther();

#ifndef SIM_FIRMWARE
#error "SIM_FIRMWARE names the firmware: baymud, sistra or cards"
#endif

namespace sim {
namespace {

std::mutex gScreenLock;
uint32_t gPixels[kWidth * kHeight] = {};
uint8_t gBacklight = 255;
uint32_t gFrame = 0;

std::mutex gKeyLock;
struct QueuedKey {
  platform::KeyEvent event;
  bool arrow = false;  // a desktop arrow key: the Cardputer's arrow with Fn held
};
std::deque<QueuedKey> gKeys;
bool gFnHeld = false;
bool gShiftHeld = false;

std::atomic<bool> gRestart{false};
std::atomic<bool> gQuit{false};
std::mutex gRestartLock;
std::string gRestartExe;

constexpr char kLayout[4][14] = {
    {'`', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', platform::kKeyDelete},
    {platform::kKeyTab, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\\'},
    {platform::kKeyFn, platform::kKeyShift, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'',
     platform::kKeyEnter},
    {platform::kKeyCtrl, platform::kKeyOpt, platform::kKeyAlt, 'z', 'x', 'c', 'v', 'b', 'n', 'm',
     ',', '.', '/', ' '},
};

bool place(char key, uint8_t& row, uint8_t& col) {
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 14; ++c) {
      if (kLayout[r][c] == key) {
        row = static_cast<uint8_t>(r);
        col = static_cast<uint8_t>(c);
        return true;
      }
    }
  }
  return false;
}

// The desktop key as a Cardputer key, or 0 for none.
char cardputerKey(SDL_Keycode sym, bool& arrow) {
  arrow = false;
  switch (sym) {
    case SDLK_UP: arrow = true; return ';';
    case SDLK_DOWN: arrow = true; return '.';
    case SDLK_LEFT: arrow = true; return ',';
    case SDLK_RIGHT: arrow = true; return '/';
    case SDLK_ESCAPE: return '`';
    case SDLK_BACKSPACE:
    case SDLK_DELETE: return platform::kKeyDelete;
    case SDLK_TAB: return platform::kKeyTab;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return platform::kKeyEnter;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT: return platform::kKeyShift;
    case SDLK_LCTRL:
    case SDLK_RCTRL: return platform::kKeyFn;
    case SDLK_LALT:
    case SDLK_RALT: return platform::kKeyOpt;
    default: break;
  }
  if (sym > 0 && sym < 0x7F) {
    uint8_t row, col;
    if (place(static_cast<char>(sym), row, col)) return static_cast<char>(sym);
  }
  return 0;
}

void usage(const char* exe) {
  std::fprintf(stderr,
               "usage: %s [--sd DIR | --no-sd] [--flash DIR] [--scale N] [--no-mic]\n"
               "  --sd DIR     the SD card's folder (default %s)\n"
               "  --no-sd      start with no card in\n"
               "  --flash DIR  the board's flash: settings, presets, projects, samples\n"
               "  --scale N    window size, N times the screen's 240x135 (default 4)\n"
               "  --no-mic     don't open the microphone\n"
               "  --computer   start with a Workshop Computer plugged in, in its boot ROM\n"
               "  --mute       no sound\n"
               "  --hidden     no window, for scripts\n"
               "  --record WAV saves everything the speaker plays\n"
               "  --script S   plays S and quits: words as in host/tools/key_script.h, plus\n"
               "               @MS to wait MS milliseconds, shot=PATH to save the screen and\n"
               "               plug to plug the Computer in or out.\n"
               "               | starts the part for the next start, after a restart\n",
               exe, SIM_DEFAULT_SD);
}

void printKeys() {
  std::fprintf(stderr,
               "Keys: the Cardputer's own, plus\n"
               "  Ctrl = Fn   Option = Opt   Esc = `   arrows = Fn + ; . , /\n"
               "  Backspace = Del   Return = Enter   Cmd+Q quits\n"
               "  F1 plugs a Workshop Computer in boot mode into the USB port, or unplugs it\n");
}

std::mutex gRecordLock;
FILE* gRecord = nullptr;
uint32_t gRecordFrames = 0;

void put32(FILE* f, uint32_t v) {
  const uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
  std::fwrite(b, 1, 4, f);
}

void put16(FILE* f, uint16_t v) {
  const uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)};
  std::fwrite(b, 1, 2, f);
}

// A 32kHz mono 16-bit WAV header, for `frames` frames.
void wavHeader(FILE* f, uint32_t frames) {
  std::fseek(f, 0, SEEK_SET);
  std::fwrite("RIFF", 1, 4, f);
  put32(f, 36 + frames * 2);
  std::fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put16(f, 1);
  put16(f, 1);
  put32(f, 32000);
  put32(f, 64000);
  put16(f, 2);
  put16(f, 16);
  std::fwrite("data", 1, 4, f);
  put32(f, frames * 2);
}

void finishRecording() {
  std::lock_guard<std::mutex> lock(gRecordLock);
  if (!gRecord) return;
  wavHeader(gRecord, gRecordFrames);
  std::fclose(gRecord);
  gRecord = nullptr;
}

void saveShot(const std::string& path) {
  constexpr int kScale = 2;
  uint32_t pixels[kWidth * kHeight];
  uint8_t backlight;
  copyPixels(pixels, backlight);
  std::vector<uint8_t> rgb(static_cast<size_t>(kWidth * kScale) * kHeight * kScale * 3);
  for (int y = 0; y < kHeight * kScale; ++y) {
    for (int x = 0; x < kWidth * kScale; ++x) {
      const uint32_t p = pixels[(y / kScale) * kWidth + x / kScale];
      uint8_t* o = &rgb[(static_cast<size_t>(y) * kWidth * kScale + x) * 3];
      o[0] = static_cast<uint8_t>(p >> 16);
      o[1] = static_cast<uint8_t>(p >> 8);
      o[2] = static_cast<uint8_t>(p);
    }
  }
  if (png::write(path.c_str(), kWidth * kScale, kHeight * kScale, rgb)) {
    std::fprintf(stderr, "Saved %s\n", path.c_str());
  } else {
    std::fprintf(stderr, "Couldn't save %s\n", path.c_str());
  }
}

void press(char key, bool pressed) {
  platform::KeyEvent k;
  k.key = key;
  k.pressed = pressed;
  place(key, k.row, k.col);
  std::lock_guard<std::mutex> lock(gKeyLock);
  gKeys.push_back({k, false});
}

// Plays a script, a word at a time, then quits.
void runScript(std::string script) {
  std::string word;
  script += ' ';
  for (char ch : script) {
    if (ch != ' ') {
      word += ch;
      continue;
    }
    if (word.empty()) continue;
    if (word[0] == '@') {
      std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(word.c_str() + 1)));
    } else if (word == "plug") {
      togglePicoboot();
    } else if (word.rfind("shot=", 0) == 0) {
      // A moment for the next frame to be drawn.
      std::this_thread::sleep_for(std::chrono::milliseconds(150));
      saveShot(word.substr(5));
    } else {
      for (const ui::RawKey& k : parseKeys(word.c_str())) {
        if (k.fn) press(platform::kKeyFn, true);
        if (k.shift) press(platform::kKeyShift, true);
        press(k.key, true);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        press(k.key, false);
        if (k.shift) press(platform::kKeyShift, false);
        if (k.fn) press(platform::kKeyFn, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
      }
    }
    word.clear();
  }
  gQuit.store(true);
}

}  // namespace

Config& config() {
  static Config c;
  return c;
}

void recordAudio(const int16_t* mono, int frames) {
  std::lock_guard<std::mutex> lock(gRecordLock);
  if (!gRecord) return;
  std::fwrite(mono, sizeof(int16_t), static_cast<size_t>(frames), gRecord);
  gRecordFrames += static_cast<uint32_t>(frames);
}

void putPixels(const uint32_t* rgb) {
  std::lock_guard<std::mutex> lock(gScreenLock);
  std::memcpy(gPixels, rgb, sizeof(gPixels));
  ++gFrame;
}

void setBacklight(uint8_t level) {
  std::lock_guard<std::mutex> lock(gScreenLock);
  gBacklight = level;
  ++gFrame;
}

void copyPixels(uint32_t* out, uint8_t& backlight) {
  std::lock_guard<std::mutex> lock(gScreenLock);
  std::memcpy(out, gPixels, sizeof(gPixels));
  backlight = gBacklight;
}

void pushKey(const platform::KeyEvent& event) {
  std::lock_guard<std::mutex> lock(gKeyLock);
  gKeys.push_back({event, false});
}

bool popKey(platform::KeyEvent& event) {
  std::lock_guard<std::mutex> lock(gKeyLock);
  if (gKeys.empty()) return false;
  const QueuedKey q = gKeys.front();
  gKeys.pop_front();
  event = q.event;
  // As the board's driver does: Fn and Shift are held from their own events.
  if (event.key == platform::kKeyFn) gFnHeld = event.pressed;
  if (event.key == platform::kKeyShift) gShiftHeld = event.pressed;
  event.fnHeld = gFnHeld || q.arrow;
  event.shiftHeld = gShiftHeld;
  return true;
}

void startFirmware() {
  xTaskCreatePinnedToCore([](void*) { app_main(); }, "main", 8192, nullptr, 1, nullptr, 0);
}

void restart(const char* nextExe) {
  {
    std::lock_guard<std::mutex> lock(gRestartLock);
    if (nextExe) gRestartExe = nextExe;
    else if (simBootOther()) gRestartExe = config().otherExe;
  }
  gRestart.store(true);
  for (;;) std::this_thread::sleep_for(std::chrono::hours(1));
}

bool restartRequested(std::string& exe) {
  if (!gRestart.load()) return false;
  std::lock_guard<std::mutex> lock(gRestartLock);
  exe = gRestartExe;
  return true;
}

}  // namespace sim

namespace {

std::string selfPath(const char* argv0) {
  char resolved[PATH_MAX];
  return realpath(argv0, resolved) ? resolved : argv0;
}

std::string siblingExe(const std::string& self, const char* name) {
  const size_t slash = self.rfind('/');
  return (slash == std::string::npos ? std::string(".") : self.substr(0, slash)) + "/" + name;
}

void makeDirs(const std::string& path) {
  for (size_t i = 1; i <= path.size(); ++i) {
    if (i == path.size() || path[i] == '/') ::mkdir(path.substr(0, i).c_str(), 0775);
  }
}

}  // namespace

int main(int argc, char** argv) {
  sim::Config& c = sim::config();
  c.firmware = SIM_FIRMWARE;
  c.partitionsCsv = SIM_PARTITIONS;
  c.flashDir = SIM_DEFAULT_FLASH;
  c.sdDir = SIM_DEFAULT_SD;
  const std::string self = selfPath(argv[0]);
  if (c.firmware == "baymud") c.otherExe = siblingExe(self, "sim_cards");
  if (c.firmware == "cards") c.otherExe = siblingExe(self, "sim_baymud");
  bool hidden = false;
  std::string script;
  std::string record;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    const bool hasValue = i + 1 < argc;
    if (arg == "--sd" && hasValue) {
      c.sdDir = argv[++i];
    } else if (arg == "--no-sd") {
      c.sdDir.clear();
    } else if (arg == "--flash" && hasValue) {
      c.flashDir = argv[++i];
    } else if (arg == "--scale" && hasValue) {
      c.scale = std::max(1, std::atoi(argv[++i]));
    } else if (arg == "--no-mic") {
      c.mic = false;
    } else if (arg == "--computer") {
      sim::togglePicoboot();
    } else if (arg == "--mute") {
      c.mute = true;
    } else if (arg == "--hidden") {
      hidden = true;
    } else if (arg == "--record" && hasValue) {
      record = argv[++i];
    } else if (arg == "--script" && hasValue) {
      script = argv[++i];
    } else {
      sim::usage(argv[0]);
      return arg == "--help" || arg == "-h" ? 0 : 2;
    }
  }
  makeDirs(c.flashDir);
  if (!record.empty()) {
    // After a restart, the recording carries on in a new file.
    const char* boot = std::getenv("SIM_BOOT");
    if (boot && std::atoi(boot) > 0) {
      if (record.size() > 4 && record.compare(record.size() - 4, 4, ".wav") == 0) record.resize(record.size() - 4);
      record += std::string("-") + boot + ".wav";
    }
    sim::gRecord = std::fopen(record.c_str(), "wb");
    if (sim::gRecord) sim::wavHeader(sim::gRecord, 0);
  }

  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
    std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  const std::string title = std::string("Cardputer sim: ") + SIM_TITLE;
  SDL_Window* window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                        sim::kWidth * c.scale, sim::kHeight * c.scale,
                                        SDL_WINDOW_ALLOW_HIGHDPI | (hidden ? SDL_WINDOW_HIDDEN : 0));
  SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!window || !renderer) {
    std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
  SDL_RenderSetLogicalSize(renderer, sim::kWidth, sim::kHeight);
  SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB888,
                                           SDL_TEXTUREACCESS_STREAMING, sim::kWidth, sim::kHeight);
  SDL_StopTextInput();

  sim::printKeys();
  if (!c.sdDir.empty()) std::fprintf(stderr, "SD card: %s\n", c.sdDir.c_str());
  std::fprintf(stderr, "Flash: %s\n", c.flashDir.c_str());
  sim::startFirmware();
  if (!script.empty()) {
    // A script's parts are split by "|", one for each start, as a mode change restarts.
    const char* boot = std::getenv("SIM_BOOT");
    int part = boot ? std::atoi(boot) : 0;
    size_t start = 0;
    while (part-- > 0 && start != std::string::npos) {
      start = script.find('|', start);
      if (start != std::string::npos) ++start;
    }
    if (start == std::string::npos) {
      std::fprintf(stderr, "The script has no part for this start, so it's done.\n");
      return 0;
    }
    const size_t end = script.find('|', start);
    std::thread(sim::runScript, script.substr(start, end == std::string::npos ? end : end - start)).detach();
  }

  std::vector<uint32_t> pixels(sim::kWidth * sim::kHeight);
  uint32_t shownFrame = ~0u;
  for (;;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT || sim::gQuit.load()) {
        sim::finishRecording();
        SDL_Quit();
        _exit(0);
      }
      if ((e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) && !e.key.repeat) {
        // Cmd is the computer's: Cmd+Q, Cmd+Tab and the like.
        if (e.key.keysym.mod & KMOD_GUI) continue;
        if (e.key.keysym.sym == SDLK_F1) {
          if (e.type == SDL_KEYDOWN) sim::togglePicoboot();
          continue;
        }
        bool arrow = false;
        const char key = sim::cardputerKey(e.key.keysym.sym, arrow);
        if (!key) continue;
        platform::KeyEvent k;
        k.key = key;
        k.pressed = e.type == SDL_KEYDOWN;
        sim::place(key, k.row, k.col);
        std::lock_guard<std::mutex> lock(sim::gKeyLock);
        sim::gKeys.push_back({k, arrow});
      }
    }

    if (sim::gQuit.load()) {
      sim::finishRecording();
      SDL_Quit();
      _exit(0);
    }
    std::string next;
    if (sim::restartRequested(next)) {
      sim::finishRecording();
      SDL_Quit();
      setenv("SIM_RESET_REASON", "sw", 1);
      const char* boot = std::getenv("SIM_BOOT");
      setenv("SIM_BOOT", std::to_string((boot ? std::atoi(boot) : 0) + 1).c_str(), 1);
      const std::string exe = next.empty() ? self : next;
      argv[0] = const_cast<char*>(exe.c_str());
      execv(exe.c_str(), argv);
      std::perror("restart");
      _exit(1);
    }

    uint32_t frame;
    uint8_t backlight;
    {
      std::lock_guard<std::mutex> lock(sim::gScreenLock);
      frame = sim::gFrame;
    }
    if (frame != shownFrame) {
      shownFrame = frame;
      sim::copyPixels(pixels.data(), backlight);
      if (backlight < 255) {
        for (uint32_t& p : pixels) {
          const uint32_t r = ((p >> 16) & 0xFF) * backlight / 255;
          const uint32_t g = ((p >> 8) & 0xFF) * backlight / 255;
          const uint32_t b = (p & 0xFF) * backlight / 255;
          p = (r << 16) | (g << 8) | b;
        }
      }
      SDL_UpdateTexture(texture, nullptr, pixels.data(), sim::kWidth * sizeof(uint32_t));
    }
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, nullptr, nullptr);
    SDL_RenderPresent(renderer);  // waits for vsync
  }
}
