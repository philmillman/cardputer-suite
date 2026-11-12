// Catches a crash's cause on its way down: ESP_ERROR_CHECK and assert give a file and line,
// anything else gives its reason and a few PCs from the backtrace. The linker wraps the
// three functions involved (see main/CMakeLists.txt), and everything here runs in IRAM and
// writes only RTC memory, since the cache may be off when it's called.
#include "crash_log.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "esp_attr.h"
#include "esp_cpu_utils.h"
#include "esp_debug_helpers.h"
#include "esp_err.h"
#include "esp_memory_utils.h"
#include "esp_private/panic_internal.h"
#include "esp_system.h"
#include "xtensa_context.h"

namespace {

constexpr uint32_t kMagic = 0x43525348u;  // "CRSH"
constexpr int kPcs = 3;

enum class Kind : uint8_t { ErrorCheck, Assert, Abort, Exception };

struct Record {
  uint32_t magic;
  Kind kind;
  int32_t code;      // the esp_err_t, for ErrorCheck
  int32_t line;
  const char* file;  // a string in flash, which is still there after the restart
  char reason[40];
  uint32_t pcs[kPcs];
};

RTC_NOINIT_ATTR Record gRecord;

IRAM_ATTR void copyString(char* out, const char* in, size_t size) {
  size_t n = 0;
  if (in && (esp_ptr_in_dram(in) || esp_ptr_in_drom(in))) {
    for (; n + 1 < size && in[n]; ++n) out[n] = in[n];
  }
  out[n] = '\0';
}

IRAM_ATTR void recordSource(Kind kind, esp_err_t code, const char* file, int line) {
  gRecord.kind = kind;
  gRecord.code = code;
  gRecord.line = line;
  gRecord.file = file;
  gRecord.reason[0] = '\0';
  for (uint32_t& pc : gRecord.pcs) pc = 0;
  gRecord.magic = kMagic;
}

const char* baseName(const char* path) {
  const char* slash = std::strrchr(path, '/');
  return slash ? slash + 1 : path;
}

}  // namespace

extern "C" {

extern char* g_panic_abort_details;

[[noreturn]] void __real__esp_error_check_failed(esp_err_t rc, const char* file, int line,
                                                 const char* function, const char* expression);
[[noreturn]] void __real___assert_func(const char* file, int line, const char* func,
                                       const char* expr);
void __real_esp_panic_handler(panic_info_t* info);

[[noreturn]] IRAM_ATTR void __wrap__esp_error_check_failed(esp_err_t rc, const char* file,
                                                           int line, const char* function,
                                                           const char* expression) {
  recordSource(Kind::ErrorCheck, rc, file, line);
  __real__esp_error_check_failed(rc, file, line, function, expression);
}

[[noreturn]] IRAM_ATTR void __wrap___assert_func(const char* file, int line, const char* func,
                                                 const char* expr) {
  recordSource(Kind::Assert, ESP_OK, file, line);
  __real___assert_func(file, line, func, expr);
}

IRAM_ATTR void __wrap_esp_panic_handler(panic_info_t* info) {
  // ESP_ERROR_CHECK and assert end in abort(), and already said where.
  const bool sourceKnown = gRecord.magic == kMagic &&
                           (gRecord.kind == Kind::ErrorCheck || gRecord.kind == Kind::Assert);
  if (!sourceKnown) {
    gRecord.file = nullptr;
    gRecord.line = 0;
    gRecord.code = 0;
    if (g_panic_abort) {
      // "abort() was called at PC 0x42012345 on core 0", which names abort's caller.
      gRecord.kind = Kind::Abort;
      copyString(gRecord.reason, g_panic_abort_details, sizeof(gRecord.reason));
    } else {
      gRecord.kind = Kind::Exception;
      copyString(gRecord.reason, info->reason, sizeof(gRecord.reason));
    }
    for (uint32_t& pc : gRecord.pcs) pc = 0;
    const auto* frame = static_cast<const XtExcFrame*>(info->frame);
    if (frame) {
      esp_backtrace_frame_t bt = {};
      bt.pc = frame->pc;
      bt.sp = frame->a1;
      bt.next_pc = frame->a0;
      bt.exc_frame = frame;
      gRecord.pcs[0] = esp_cpu_process_stack_pc(bt.pc);
      for (int i = 1; i < kPcs && bt.next_pc && esp_backtrace_get_next_frame(&bt); ++i) {
        gRecord.pcs[i] = esp_cpu_process_stack_pc(bt.pc);
      }
    }
    gRecord.magic = kMagic;
  }
  __real_esp_panic_handler(info);
}

}  // extern "C"

namespace app {

int takeCrashLines(char* first, char* second, size_t size) {
  first[0] = second[0] = '\0';
  const Record record = gRecord;
  gRecord.magic = 0;
  const esp_reset_reason_t reason = esp_reset_reason();
  const bool crashed =
      reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT;
  if (!crashed || record.magic != kMagic) return 0;

  const char* file = record.file && esp_ptr_in_drom(record.file) ? baseName(record.file) : "?";
  switch (record.kind) {
    case Kind::ErrorCheck:
      std::snprintf(first, size, "%s %s:%d", esp_err_to_name(record.code), file,
                    static_cast<int>(record.line));
      return 1;
    case Kind::Assert:
      std::snprintf(first, size, "assert %s:%d", file, static_cast<int>(record.line));
      return 1;
    case Kind::Abort: {
      const char* at = std::strstr(record.reason, "PC 0x");
      std::snprintf(first, size, "abort() at %.8s", at ? at + 5 : "?");
      break;
    }
    case Kind::Exception:
      std::snprintf(first, size, "%s", record.reason[0] ? record.reason : "exception");
      break;
  }
  int n = std::snprintf(second, size, "pc");
  for (uint32_t pc : record.pcs) {
    if (!pc || n >= static_cast<int>(size)) break;
    n += std::snprintf(second + n, size - static_cast<size_t>(n), " %08lx",
                       static_cast<unsigned long>(pc));
  }
  return 2;
}

}  // namespace app
