#include "BlePadEvents.h"
#include "BlePadSession.h"
#include <cassert>
#include <cstring>

static const Pad held{1000, -800, 200, -300, 15, 0, true};

static void neutral(BlePadSession &s) {
  const Pad p = s.read();
  assert(!p.connected && !p.buttons && !p.lx && !p.ly && !p.rx && !p.ry);
}

static void windows() {
  BlePadSession s;
  assert(!strcmp(s.status(0), "idle") && !s.begin(0, 0));
  // A deadline of zero used to look like a closed window.
  const uint32_t start = uint32_t(0) - 30000;
  assert(s.pair(start));
  const auto window = s.window(start);
  assert(window && !strcmp(s.status(start), "pairing"));
  assert(s.pair(start + 5000) && s.window(start + 5000) == window);
  const auto id = s.begin(window, start + 29999);
  assert(id && !strcmp(s.status(start + 29999), "connecting"));
  s.report(id, held);
  assert(!s.validate(id, 0) && !s.active(id, 0));
  assert(!strcmp(s.status(0), "idle"));
  neutral(s);

  assert(s.pair(10));
  const auto scan = s.window(10);
  s.cancel();
  assert(s.pair(10)); // Same millisecond, different scan.
  assert(!s.begin(scan, 10));
  const auto candidate = s.begin(s.window(10), 10);
  assert(candidate);
  s.cancel();
  s.report(candidate, held);
  assert(!s.validate(candidate, 11) && !s.play(candidate));
  neutral(s);
}

static void recovery() {
  BlePadSession s;
  s.setSaved(true);
  assert(!strcmp(s.status(0), "reconnecting"));
  const auto reconnect = s.begin(0, 0);
  assert(reconnect && s.pair(1));
  s.report(reconnect, held);
  assert(!s.validate(reconnect, 2) && !s.begin(0, 2));
  assert(!strcmp(s.status(2), "pairing"));
  s.cancel();
  assert(!strcmp(s.status(3), "reconnecting"));
  const auto id = s.begin(0, 4);
  assert(id && !s.validate(id, 5));
  s.report(id, held);
  assert(s.validate(id, 6) && s.play(id));
  s.cancel(); // Cancel only affects a pairing window.
  assert(!s.pair(7) && !strcmp(s.status(7), "connected"));
  assert(s.read().buttons == 15);
  BlePadEvents events;
  StaticJsonDocument<320> doc;
  assert(events.update(10, true, s.read(), doc));
  s.disconnect();
  neutral(s);
  doc.clear();
  assert(events.update(35, true, s.read(), doc));
  assert(doc["player"] == 2 && doc["connected"] == false && doc["buttons"] == 0);
  assert(!events.update(60, true, s.read(), doc));
  assert(!strcmp(s.status(8), "reconnecting"));
  const auto retry = s.begin(0, 9);
  s.report(id, held); // Late notification from the old subscription.
  assert(retry && !s.validate(retry, 10));
  s.report(retry, held);
  assert(s.validate(retry, 11));
  s.disconnect(); // Lost link between first report and publication.
  assert(!s.play(retry));
  neutral(s);
}

static void forgetAndOutput() {
  BlePadSession s;
  BlePadEvents events;
  StaticJsonDocument<320> doc;
  auto emit = [&](uint32_t now, bool playing) {
    doc.clear();
    return events.update(now, playing, s.read(), doc);
  };
  assert(s.pair(0));
  const auto id = s.begin(s.window(1), 1);
  assert(id);
  s.report(id, held);
  assert(s.validate(id, 2) && !s.window(2));
  neutral(s); // Wait for persistence.
  s.setSaved(true);
  assert(s.play(id) && emit(10, true));
  assert(doc["player"] == 2 && doc["connected"] == true && doc["buttons"] == 15);
  assert(doc["axes"][0] == 1000 && doc["axes"][3] == -300);
  assert(!emit(209, true) && emit(210, true));
  Pad released{};
  released.connected = true;
  s.report(id, released);
  assert(emit(220, true) && !emit(1219, true) && emit(1220, true));
  s.report(id, held);
  assert(emit(1230, false));
  s.forget();
  s.report(id, held);
  assert(s.needsForget() && !s.pair(1240) && !strcmp(s.status(1240), "forgetting"));
  neutral(s);
  assert(emit(1240, false) && !emit(1250, false) && emit(1260, true));
  assert(!doc.overflowed() && doc["type"] == "pad" && doc["player"] == 2);
  assert(doc["connected"] == false && doc["buttons"] == 0 && doc["axes"].size() == 4);
  for (int i = 0; i < 4; ++i) assert(doc["axes"][i] == 0);
  assert(!emit(3000, true));
  s.fail(); // Failed erase stays pending for the worker to retry.
  assert(s.needsForget() && !strcmp(s.status(3000), "failed"));
  s.forgotten();
  assert(!strcmp(s.status(3001), "idle") && !s.begin(0, 3001));
  assert(s.pair(3002));
  s.forget();
  assert(!s.window(3003) && !s.begin(0, 3003));
}

int main() {
  windows();
  recovery();
  forgetAndOutput();
}
