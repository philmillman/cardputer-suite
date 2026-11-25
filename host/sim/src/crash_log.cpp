// The simulator doesn't crash into a restart the way the board does: a crash stops it, and
// the terminal shows why. So there's never a crash record to show.
#include "../../../firmware/main/app/crash_log.h"

namespace app {
int takeCrashLines(char*, char*, size_t) { return 0; }
}  // namespace app
