// Included ahead of every firmware source in the simulator. The firmware's files live
// under /sd and its flash mounts (/data and the like); here those are folders on this
// computer, so every file call goes through a function that swaps the prefix.
#pragma once
#ifdef __cplusplus
#include <cstdio>
#include <cstdlib>
#endif
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif
FILE* sim_fopen(const char* path, const char* mode);
DIR* sim_opendir(const char* path);
int sim_stat(const char* path, struct stat* out);
int sim_mkdir(const char* path, mode_t mode);
int sim_rename(const char* from, const char* to);
int sim_remove(const char* path);
int sim_unlink(const char* path);
int sim_rmdir(const char* path);
#ifdef __cplusplus
}
namespace std {
using ::sim_fopen;
using ::sim_remove;
using ::sim_rename;
}  // namespace std
#endif

#define fopen(...) sim_fopen(__VA_ARGS__)
#define opendir(...) sim_opendir(__VA_ARGS__)
#define stat(...) sim_stat(__VA_ARGS__)
#define mkdir(...) sim_mkdir(__VA_ARGS__)
#define rename(...) sim_rename(__VA_ARGS__)
#define remove(...) sim_remove(__VA_ARGS__)
#define unlink(...) sim_unlink(__VA_ARGS__)
#define rmdir(...) sim_rmdir(__VA_ARGS__)
