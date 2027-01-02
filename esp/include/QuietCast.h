#pragma once
#include <Arduino.h>

// The sender logs the application, session, transport and untrusted peer
// strings. Only its .cpp receives this header. Leave bridge USB I/O intact.
struct QuietCastConsole {
  template <class... Args> void printf(Args...) const {}
  void println(const char *) const {}
};
#undef Serial
#define Serial QuietCastConsole()
