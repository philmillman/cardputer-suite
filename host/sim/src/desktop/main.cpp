// The Cardputer simulator on the desktop: runs a firmware's own app_main on a thread, with
// an SDL window as its screen and keyboard. See host/sim/README.md.
#include <SDL.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "sim/sim.h"

#ifndef SIM_FIRMWARE
#error "SIM_FIRMWARE names the firmware: baymud, sistra, clack or cards"
#endif

namespace {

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
    case SDLK_LALT: return platform::kKeyOpt;
    case SDLK_RALT: return platform::kKeyAlt;
    default: break;
  }
  if (sym > 0 && sym < 0x7F) {
    uint8_t row, col;
    if (sim::place(static_cast<char>(sym), row, col)) return static_cast<char>(sym);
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
               "  Ctrl = Fn   left Option = Opt   right Option = Alt   Esc = `   arrows = Fn + ; . , /\n"
               "  Backspace = Del   Return = Enter   Cmd+Q quits\n"
               "  F1 plugs a Workshop Computer in boot mode into the USB port, or unplugs it\n"
               "  Dragging with the mouse tilts the board, F2 shakes it and F3 levels it\n");
}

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

// Which start this is: 0 when a person started it, then one more for each restart.
int bootNumber() {
  const char* boot = std::getenv("SIM_BOOT");
  return boot ? std::atoi(boot) : 0;
}

[[noreturn]] void quit() {
  sim::finishRecording();
  SDL_Quit();
  _exit(0);
}

}  // namespace

int main(int argc, char** argv) {
  sim::Config& c = sim::config();
  c.firmware = SIM_FIRMWARE;
  c.partitionsCsv = SIM_PARTITIONS;
  c.flashDir = SIM_DEFAULT_FLASH;
  c.sdDir = SIM_DEFAULT_SD;
  c.restarted = bootNumber() > 0;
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
      usage(argv[0]);
      return arg == "--help" || arg == "-h" ? 0 : 2;
    }
  }
  makeDirs(c.flashDir);
  if (!record.empty()) {
    // After a restart, the recording carries on in a new file.
    if (bootNumber() > 0) {
      if (record.size() > 4 && record.compare(record.size() - 4, 4, ".wav") == 0) record.resize(record.size() - 4);
      record += "-" + std::to_string(bootNumber()) + ".wav";
    }
    sim::startRecording(record);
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

  printKeys();
  if (!c.sdDir.empty()) std::fprintf(stderr, "SD card: %s\n", c.sdDir.c_str());
  std::fprintf(stderr, "Flash: %s\n", c.flashDir.c_str());
  sim::startFirmware();
  if (!script.empty()) {
    // A script's parts are split by "|", one for each start, as a mode change restarts.
    int part = bootNumber();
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
      if (e.type == SDL_QUIT) quit();
      // A drag tilts the board: across the window is 60 degrees either way, and the tilt
      // stays where the drag leaves it.
      if (e.type == SDL_MOUSEMOTION && (e.motion.state & SDL_BUTTON_LMASK)) {
        int w = 0;
        int h = 0;
        SDL_GetWindowSize(SDL_GetWindowFromID(e.motion.windowID), &w, &h);
        float roll = 0.0f;
        float pitch = 0.0f;
        sim::tilt(roll, pitch);
        if (w > 0 && h > 0) {
          roll = std::max(-60.0f, std::min(60.0f, roll + 120.0f * e.motion.xrel / w));
          pitch = std::max(-60.0f, std::min(60.0f, pitch + 120.0f * e.motion.yrel / h));
          sim::setTilt(roll, pitch);
        }
      }
      if ((e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) && !e.key.repeat) {
        // Cmd is the computer's: Cmd+Q, Cmd+Tab and the like.
        if (e.key.keysym.mod & KMOD_GUI) continue;
        if (e.key.keysym.sym == SDLK_F1) {
          if (e.type == SDL_KEYDOWN) sim::togglePicoboot();
          continue;
        }
        if (e.key.keysym.sym == SDLK_F2) {
          if (e.type == SDL_KEYDOWN) sim::shake();
          continue;
        }
        if (e.key.keysym.sym == SDLK_F3) {
          if (e.type == SDL_KEYDOWN) sim::setTilt(0.0f, 0.0f);
          continue;
        }
        bool arrow = false;
        const char key = cardputerKey(e.key.keysym.sym, arrow);
        if (!key) continue;
        platform::KeyEvent k;
        k.key = key;
        k.pressed = e.type == SDL_KEYDOWN;
        sim::pushKey(k, arrow);
      }
    }
    if (sim::quitRequested()) quit();

    std::string next;
    if (sim::restartRequested(next)) {
      sim::finishRecording();
      SDL_Quit();
      setenv("SIM_BOOT", std::to_string(bootNumber() + 1).c_str(), 1);
      const std::string exe = next.empty() ? self : next;
      argv[0] = const_cast<char*>(exe.c_str());
      execv(exe.c_str(), argv);
      std::perror("restart");
      _exit(1);
    }

    const uint32_t frame = sim::frameCount();
    if (frame != shownFrame) {
      shownFrame = frame;
      uint8_t backlight;
      sim::copyPixels(pixels.data(), backlight);
      if (backlight < 255) {
        const uint32_t scale = static_cast<uint32_t>(sim::perceivedBacklight(backlight) * 256.0f);
        for (uint32_t& p : pixels) {
          const uint32_t r = ((p >> 16) & 0xFF) * scale >> 8;
          const uint32_t g = ((p >> 8) & 0xFF) * scale >> 8;
          const uint32_t b = (p & 0xFF) * scale >> 8;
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
