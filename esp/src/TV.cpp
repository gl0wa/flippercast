#include "Bridge.h"
#include "Session.h"
#include <ESP32Cast.h>
#include <ESPmDNS.h>
#include <Preferences.h>

namespace fc {
static bool discovery;
static esp32cast::Sender cast;
static esp32cast::ReceiverList displays;
static Preferences prefs;
static std::string preferred, current;
static IPAddress address;
static bool network, requested, greeted, confirming;
static uint32_t retry, lastHello, confirmAt;
static String confirmSession;

IPAddress target() { return address; }

bool playing() {
  if (!network || !WiFi.isConnected()) return false;
  return cast.hasStatus() && cast.playing() && !cast.busy();
}

uint32_t connectedSession() {
  static Session session;
  return session.observe(playing(), cast.sessionId(), cast.transportId());
}

bool send(const char *line) {
  return playing() && cast.sendMessage(line);
}

const char *tvState() {
  if (!configured) return "setup";
  if (!network) return "offline";
  if (playing()) return "connected";
  if (cast.busy()) return cast.playing() ? "stopping" : "launching";
  if (confirming) return "replace";
  if (requested || (cast.connected() && !cast.hasStatus())) return "connecting";
  if (!cast.connected() && cast.playing()) return "reconnecting";
  return "idle";
}

void beginTV() {
  prefs.begin("fc-target");
  preferred = prefs.getString("id", "").c_str();
  cast.setApplication(settings.appId);
  if (settings.unverified) cast.allowUnverifiedPeer();
  else cast.setDeviceVerifier([](const uint8_t *leaf, const uint8_t *key) {
    return verifyTV(current.c_str(), leaf, key);
  });
  cast.onMessage(channel, feedback);
}

static bool discover(bool publish) {
  if (!discovery) discovery = esp32cast::beginDiscovery("flippercast");
  if (!discovery) { error("mdns"); return false; }
  esp32cast::discover(displays, preferred);
  if (!publish) return true;
  StaticJsonDocument<256> doc;
  for (int i = 0; i < displays.count; ++i) {
    doc.clear();
    doc["v"] = 1;
    doc["type"] = "tv";
    doc["index"] = i;
    const auto &name = displays.entries[i].name;
    doc["name"] = name.size() <= 64 ? name.c_str() : "Cast display";
    event(doc);
  }
  doc.clear();
  doc["v"] = 1;
  doc["type"] = "discovered";
  doc["count"] = displays.count;
  event(doc);
  return true;
}

static void launch(bool confirmed) {
  requested = false;
  if (cast.playing() || cast.busy()) return error("busy");
  const bool valid = confirming && confirmSession == cast.sessionId() && millis() - confirmAt <= 6000;
  if (confirmed && !valid) return error("expired");
  if (!confirmed && valid) return error("replace");
  confirming = false;
  if (!confirmed) cast.setApplication(settings.appId);  // Reset any stale replacement prompt.
  if (!cast.launch()) {
    if (cast.status() != "Replace?") return error("launch");
    confirmAt = millis();
    confirmSession = cast.sessionId();
    confirming = true;
    return error("replace");
  }
  if (preferred != current && prefs.putString("id", current.c_str()) == current.size()) preferred = current;
}

void commandTV(JsonObjectConst doc) {
  if (!configured || !network) return error("offline");
  if (doc["type"] == "stop") {
    requested = confirming = false;
    if (!cast.stop()) error("not_owned");
    return;
  }
  if (cast.playing() || cast.busy() || requested) return error("busy");
  if (doc["type"] == "discover") {
    discover(true);
    return;
  }
  if (doc["type"] != "launch") return error("command");
  const bool confirmed = doc["confirm"].is<bool>() && doc["confirm"].as<bool>();
  int index = -1;
  if (doc.containsKey("index")) {
    if (!doc["index"].is<unsigned>() || doc["index"].as<unsigned>() >= unsigned(displays.count))
      return error("index");
    index = doc["index"];
  } else {
    if (!displays.count && !discover(true)) return;
    if (preferred.empty() && displays.count == 1) index = 0;
    for (int i = 0; i < displays.count; ++i)
      if (!preferred.empty() && displays.entries[i].id == preferred) index = i;
  }
  if (index < 0) return error(displays.count ? "choose_tv" : "no_tv");
  auto &tv = displays.entries[index];
  if (tv.id.empty() || tv.id.size() > 96) return error("tv_id");
  if (confirmed && (current != tv.id || !cast.hasStatus())) return error("expired");
  if (current != tv.id || uint32_t(address) != tv.ip) {
    cast.close("Selecting");
    confirming = false;
    current = tv.id;
    address = IPAddress(tv.ip);
  }
  if (cast.hasStatus()) return launch(confirmed);
  requested = true;
  retry = millis();
}

void pollTV() {
  if (!configured) return;
  if (!WiFi.isConnected()) {
    if (network) {
      network = requested = confirming = greeted = false;
      if (discovery) MDNS.end();
      discovery = false;
      cast.close("Disconnected");
      displays.count = 0;
    }
    return;
  }
  network = true;
  if (!cast.connected() && (requested || cast.playing()) && int32_t(millis() - retry) >= 0) {
    // Re-resolve by ID after loss. Never apply ownership to a different display.
    bool found = requested;
    if (!requested && discover(false)) {
      for (int i = 0; i < displays.count; ++i) {
        if (displays.entries[i].id != current) continue;
        address = IPAddress(displays.entries[i].ip);
        found = true;
        break;
      }
    }
    if (found && !cast.open(address)) {
      error(castOpenError(cast.status().c_str()));
      requested = false;
    }
    retry = millis() + 5000;
  }
  bool pending = cast.busy();
  cast.poll();
  if (!cast.connected()) {
    if (requested || pending) error("disconnected");
    requested = confirming = greeted = false;
    return;
  }
  if (pending && !cast.busy() && cast.status() != "Ready" && cast.status() != "Connected")
    error(cast.status() == "NOT_FOUND" ? "app_not_found" : "cast_failed");
  if (confirming && (confirmSession != cast.sessionId() || millis() - confirmAt > 6000)) confirming = false;
  if (requested && cast.hasStatus()) launch(false);
  if (!playing()) greeted = false;
  else if (!greeted || millis() - lastHello > 15000) {
    greeted = send(R"({"v":1,"type":"hello"})");
    lastHello = millis();
  }
}
}  // namespace fc
