// SPDX-License-Identifier: GPL-2.0-only
// The priority of the radio's busy threads (from kepyur's native/radio/radio.cpp).
#pragma once

namespace fpv {

// Raise this thread's priority (~ nice -10): the USB stream thread must never miss a chip deadline, and the threads
// that decode must keep up with the stream. Best effort: logs what the OS allowed.
void boost_thread(const char *what);

}  // namespace fpv
