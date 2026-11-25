// The firmware's paths, /sd and its flash mounts, as folders on this computer.
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "sim/sim.h"

namespace sim {
namespace {

std::mutex gMountLock;
std::vector<std::pair<std::string, std::string>>& mounts() {
  static std::vector<std::pair<std::string, std::string>> list;
  return list;
}

bool under(const char* path, const std::string& prefix) {
  const size_t n = prefix.size();
  return std::strncmp(path, prefix.c_str(), n) == 0 && (path[n] == '\0' || path[n] == '/');
}

}  // namespace

void mount(const char* mountPoint, const std::string& hostDir) {
  std::lock_guard<std::mutex> lock(gMountLock);
  mounts().emplace_back(mountPoint, hostDir);
}

std::string hostPath(const char* path) {
  if (!path) return "";
  if (under(path, "/sd")) {
    // With no card, /sd points nowhere, so every open fails as on the board.
    const std::string& sd = config().sdDir;
    return sd.empty() ? std::string("/nonexistent-sd") + (path + 3) : sd + (path + 3);
  }
  std::lock_guard<std::mutex> lock(gMountLock);
  for (const auto& [point, dir] : mounts()) {
    if (under(path, point)) return dir + (path + point.size());
  }
  return path;
}

}  // namespace sim

extern "C" {

FILE* sim_fopen(const char* path, const char* mode) {
  return ::fopen(sim::hostPath(path).c_str(), mode);
}

DIR* sim_opendir(const char* path) { return ::opendir(sim::hostPath(path).c_str()); }

int sim_stat(const char* path, struct stat* out) {
  return ::stat(sim::hostPath(path).c_str(), out);
}

int sim_mkdir(const char* path, mode_t mode) { return ::mkdir(sim::hostPath(path).c_str(), mode); }

int sim_rename(const char* from, const char* to) {
  return ::rename(sim::hostPath(from).c_str(), sim::hostPath(to).c_str());
}

int sim_remove(const char* path) { return ::remove(sim::hostPath(path).c_str()); }

int sim_unlink(const char* path) { return ::unlink(sim::hostPath(path).c_str()); }

int sim_rmdir(const char* path) { return ::rmdir(sim::hostPath(path).c_str()); }

}  // extern "C"
