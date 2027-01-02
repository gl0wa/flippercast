#include "Bridge.h"
#include "Session.h"
#include <ESP32Cast.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include "LocalTV.h"
#include "LocalDiscovery.h"

namespace fc {
static bool discovery;
static LocalTV local;
static LocalDiscovery nearby;

static uint32_t packed(IPAddress ip) {
  return uint32_t(ip[0]) << 24 | uint32_t(ip[1]) << 16 | uint32_t(ip[2]) << 8 | ip[3];
}

static void findLocal() {
  nearby.reset(millis());
  if (!discovery) discovery = MDNS.begin("flippercast");
  if (!discovery) return error("mdns");
  int count = MDNS.queryService("flippercast", "tcp");
  StaticJsonDocument<192> reply;
  for (int i = 0; i < count && nearby.count < 8; ++i) {
    IPAddress ip = MDNS.IP(i);
    if (!nearby.add(packed(ip), MDNS.port(i), packed(WiFi.localIP()), packed(WiFi.subnetMask()))) continue;
    reply.clear();
    reply["v"] = 1;
    reply["type"] = "tv";
    reply["index"] = nearby.count - 1;
    // Show only the address to compare with the pairing panel. Ignore untrusted TXT and names.
    reply["name"] = ip.toString();
    event(reply);
  }
  reply.clear();
  reply["v"] = 1;
  reply["type"] = "discovered";
  reply["count"] = nearby.count;
  event(reply);
}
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
  return settings.local() ? local.playing() : cast.hasStatus() && cast.playing() && !cast.busy();
}

uint32_t connectedSession() {
  static Session session;
  return session.observe(playing(), cast.sessionId(), cast.transportId());
}

bool send(const char *line) {
  return playing() && (settings.local() ? local.send(line) : cast.sendMessage(line));
}

bool postSd(const char *body, char *response) {
  if (!settings.local() || !playing()) return false;
  String reply;
  if (!local.send(body, response ? &reply : nullptr)) return false;
  if (response) {
    if (reply.length() > limit || reply.length() != strlen(reply.c_str())) return false;
    memcpy(response, reply.c_str(), reply.length() + 1);
  }
  return true;
}

const char *tvState() {
  if (!configured) return "setup";
  if (!network) return "offline";
  if (playing()) return "connected";
  if (settings.local()) return local.pending() ? "pending" : "local";
  if (cast.busy()) return cast.playing() ? "stopping" : "launching";
  if (confirming) return "replace";
  if (requested || (cast.connected() && !cast.hasStatus())) return "connecting";
  if (!cast.connected() && cast.playing()) return "reconnecting";
  return "idle";
}

void beginTV() {
  if (settings.local()) {
    if (settings.automatic()) return;
    address.fromString(settings.host);
    local.begin(settings.host);
    return;
  }
  prefs.begin("fc-target");
  preferred = prefs.getString("id", "").c_str();
  cast.setApplication(settings.appId);
  if (settings.unverified) cast.allowUnverifiedPeer();
  else cast.setFingerprint(settings.sha256);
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
  if (settings.local()) {
    if (doc["type"] == "stop") {
      if (!local.stop()) error("revoke");
      return;
    }
    if (local.playing() || local.pending()) return error("busy");
    if (doc["type"] == "discover") return findLocal();
    if (doc["type"] != "local" || !text(doc["code"], 6, 6)) return error("local_mode");
    if (doc.containsKey("host")) {
      IPAddress selected;
      if (!text(doc["host"], 7, 15) || !selected.fromString(doc["host"].as<const char *>()) ||
          selected.toString() != doc["host"].as<const char *>() ||
          !nearby.contains(packed(selected), millis())) return error("Find local TVs again");
      address = selected;
    } else {
      if (settings.automatic()) return error("Find local TVs first");
      address.fromString(settings.host);
    }
    local.begin(address.toString().c_str());
    String prefix = local.pair(doc["code"].as<const char *>());
    if (prefix.isEmpty()) return error("pair_failed");
    StaticJsonDocument<128> reply;
    reply["v"] = 1;
    reply["type"] = "pending";
    reply["ticket"] = prefix;
    return event(reply);
  }
  if (doc["type"] == "local") return error("hybrid_mode");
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
      nearby.reset(millis());
      if (discovery) MDNS.end();
      discovery = false;
      if (!settings.local()) {
        cast.close("Disconnected");
        displays.count = 0;
      }
    }
    return;
  }
  network = true;
  if (settings.local()) {
    if (!local.poll(feedback)) error("pair_failed");
    return;
  }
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
    if (!found || !cast.open(address)) {
      if (requested) error("connect");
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
