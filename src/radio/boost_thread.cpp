// SPDX-License-Identifier: GPL-2.0-only
#include "boost_thread.h"

#include "log.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace fpv {

void boost_thread(const char *what) {
#ifdef _WIN32
  const int tid = static_cast<int>(GetCurrentThreadId());
  const int rc = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST) ? 0 : -1;  // ~ nice -10
#else
  const int tid = static_cast<int>(gettid());
  const int rc = setpriority(PRIO_PROCESS, tid, -10);
#endif
  KP_LOGI("radio: %s thread %d nice -10: %s", what, tid, rc == 0 ? "ok" : "refused");
}

}  // namespace fpv
