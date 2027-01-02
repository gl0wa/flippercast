#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR >= 3
#define mbedtls_sha256_starts_ret mbedtls_sha256_starts
#define mbedtls_sha256_update_ret mbedtls_sha256_update
#define mbedtls_sha256_finish_ret mbedtls_sha256_finish
#endif
#include "WireCast.h"
#include "Session.h"
#include "../src/main.cpp"

// The real serial handlers, Cast framing, transfer and HTTP server. No board,
// radio, serial port, receiver or network is involved.
Radio WiFi;
Platform ESP;
HardwareSerial Serial, Serial1;
uint32_t now;
using std::string;
static bool active, started;
static String app = "private-session", transport = "private-transport";
static string sent;

namespace fc {
void beginTV() { started = true; }
void pollTV() {}
bool playing() { return active; }
const char *tvState() { return active ? "connected" : "idle"; }
void commandTV(JsonObjectConst) { assert(false); }
IPAddress target() { return {2}; }
uint32_t connectedSession() {
  static Session token;
  return token.observe(playing(), app, transport);
}
bool send(const char *line) {
  assert(active && configured);
  uint8_t bytes[1024];
  size_t n = wirecast::frame(bytes, sizeof bytes, transport.c_str(), channel, line);
  wirecast::Message msg;
  assert(n && msg.parse(bytes + 4, n - 4) && msg.ns.is(channel) && msg.json.is(line));
  sent = line;
  return true;
}
}  // namespace fc

static void reset() {
  Serial.log.clear();
  Serial1.log.clear();
  sent.clear();
}
static void tv(const string &frame) {
  reset();
  fc::feedback(reinterpret_cast<const uint8_t *>(frame.data()), frame.size());
}
static void uart(const string &frame, bool usb = false) {
  reset();
  fc::Lines wire;
  for (auto c : frame + "\n") wire.push(c, [usb](char *line) { fc::handle(line, usb); });
}
static void request(const string &frame, bool valid = true) {
  tv(frame);
  assert(Serial.log.empty() && sent.empty() && Serial1.log == (valid ? frame + "\n" : ""));
}
static void reply(const string &frame, bool valid = true) {
  uart(frame);
  assert(sent == (valid ? frame : ""));
  assert(Serial.log.empty() || (!valid && Serial.log.find("\"code\":\"frame\"") != string::npos));
}
static uint32_t status(bool connected) {
  active = connected;
  uart(R"({"v":1,"type":"status"})");
  StaticJsonDocument<1536> doc;
  assert(Serial.log == Serial1.log && !deserializeJson(doc, Serial1.log));
  assert(Serial.log.find("private-") == string::npos);
  assert(doc["playing"] == active && doc["session"].is<uint32_t>());
  uint32_t n = doc["session"];
  assert((active ? n > 0 : !n) && n <= INT32_MAX);
  return n;
}
static string many(const string &item, int count) {
  string out = "[";
  for (int i = 0; i < count; ++i) out += (i ? "," : "") + item;
  return out + "]";
}

static void bootProfiles() {
  // Construct the old on-flash layout independently of the current struct.
  struct Legacy {
    char ssid[33], password[64], appId[9], sha256[65], host[16];
    uint8_t unverified;
  } old{"demo", "example!", "", "", "auto", 0};
  auto boot = [&](bool configured) {
    reset();
    started = false;
    fc::store.blob.assign(reinterpret_cast<const char *>(&old), sizeof old);
    fc::begin();
    assert(started == configured && fc::configured == configured && !fc::store.writes);
    StaticJsonDocument<1536> doc;
    assert(!deserializeJson(doc, Serial.log) && doc["configured"] == configured);
    assert(doc["mode"] == (configured ? "hybrid" : "setup"));
    assert(Serial.log.find("example!") == string::npos);
  };
  boot(false); // Local only.
  strcpy(old.appId, "1234abcd");
  boot(false); // Missing pin.
  old.unverified = 1;
  boot(false); // Never reactivate an unverified profile from local mode.
  old.host[0] = 0;
  boot(true); // Previously opted-in Cast development profile.
  old.unverified = 0;
  strcpy(old.sha256, string(64, 'b').c_str());
  boot(true); // Previously pinned Cast profile.
  strcpy(old.host, "auto");
  old.unverified = 2;
  boot(false);
  old.unverified = 0;
  old.sha256[0] = 'z';
  boot(false);
  old.sha256[0] = 'b';
  boot(true);
  assert(!fc::settings.unverified && !strcmp(fc::settings.sha256, old.sha256));
  assert(!strcmp(fc::settings.appId, old.appId) && !strcmp(fc::settings.ssid, old.ssid));
  for (bool usb : {false, true}) {
    for (auto line : {R"({"v":1,"type":"local","code":"123456"})",
                      R"({"v":1,"type":"mode","mode":"local","confirm":true})",
                      R"({"v":1,"type":"sd_get","offset":0})",
                      R"({"v":1,"type":"sd_result","status":"installed"})"}) {
      uart(line, usb);
      assert(sent.empty() && Serial.log.find("\"code\":\"command\"") != string::npos);
    }
  }
  uart(R"({"v":1,"type":"provision","ssid":"demo","password":"","mode":"local","host":"auto"})", true);
  assert(Serial.log.find("\"code\":\"settings\"") != string::npos && !fc::store.writes);
}

int main() {
  bootProfiles();
  const string list = R"({"v":1,"type":"request","action":"music","command":"list","seq":1,"page":0})";
  const string play = R"({"v":1,"type":"request","action":"music","command":"play","seq":65535,"id":65535})";
  const string close = R"({"v":1,"type":"request","action":"music","command":"close","seq":3})";
  const string music = R"({"v":1,"type":"music","seq":65535,"status":"page","page":65535,"more":true,"items":)";
  const string item = R"({"id":65535,"title":")";
  const string fullTitle = string(55, 'x') + "𝄞楽é";
  const string full = music + many(item + fullTitle + "\"}", 4) + "}";
  const string digest = "\"" + string(64, 'b') + "\"";
  const string hashes = R"({"v":1,"type":"library","status":"page","page":0,"more":false,"hashes":)";
  const string library = R"({"v":1,"type":"request","action":"library","command":")";
  assert(fullTitle.size() == 64 && full.size() <= 500);
  assert(!status(false));
  request(list, false);
  reply(full, false);
  // A new connection and its first request are delivered by the same poll.
  active = true;
  tv(list);
  assert(Serial1.log == Serial.log + list + "\n" && Serial.log.find("\"session\":2147483647") != string::npos);
  uint32_t first = status(true);
  assert(first == INT32_MAX && status(true) == first);

  request(list);
  reply(R"({"v":1,"type":"music","seq":1,"status":"waiting"})");
  reply(full);
  reply(music + "[]}");
  for (auto state : {"waiting", "denied", "busy", "missing", "error", "playing", "closed", "unsupported"})
    reply(string(R"({"v":1,"type":"music","seq":1,"status":")") + state + "\"}");
  request(library + R"(list","page":65535})");
  for (auto action : {"save", "remove"}) request(library + action + "\",\"sha256\":" + digest + "}");
  for (auto state : {"saved", "removed", "error"})
    reply(string(R"({"v":1,"type":"library","status":")") + state + "\",\"sha256\":" + digest + "}");
  reply(hashes + "[]}");
  reply(hashes + many(digest, 5) + "}");
  request(R"({"v":1,"type":"request","action":"player","command":"list"})");
  uart(full, true);
  assert(sent.empty() && Serial.log.empty());
  uart(hashes + many(digest, 5) + "}", true);
  assert(sent.empty() && Serial.log.empty());
  tv(R"({"v":1,"type":"state","name":"private-label"})");
  assert(Serial.log.empty() && !Serial1.log.empty());
  StaticJsonDocument<192> discovery;
  discovery["type"] = "tv";
  discovery["name"] = "private-label";
  fc::event(discovery);
  assert(Serial.log.empty());

  // Validate both the input size and the canonical rendering. No oversized
  // or ambiguous request may become a different Flipper operation.
  tv(list + string(500 - list.size(), ' '));
  assert(Serial1.log == list + "\n");
  request(list + string(501 - list.size(), ' '), false);
  uart(full + string(500 - full.size(), ' '));
  assert(sent == full);
  reply(full + string(501 - full.size(), ' '), false);
  request(list + list, false);
  request(list + char(0), false);
  request(play.substr(0, play.size() - 1) + R"(,"id":1})", false);
  request(list.substr(0, list.size() - 1) + R"(,"path":"extra"})", false);
  request(library + R"(remove","sha256":"*"})", false);
  request(library + R"(save","sha256":")" + string(64, 'A') + "\"}", false);
  request(library + R"(list","page":-1})", false);
  request(library + R"(list","page":true})", false);
  request(R"({"v":1,"type":"request","action":"music","command":"close","seq":1,"page":0})", false);
  for (auto bad : {"0", "-1", "65536", "1.5", "true", "null", "\"1\"", "01", "+1", "1e0"}) {
    request(string(R"({"v":1,"type":"request","action":"music","command":"play","seq":)") + bad + ",\"id\":1}", false);
    reply(string(R"({"v":1,"type":"music","seq":)") + bad + ",\"status\":\"playing\"}", false);
  }
  for (string bad : {"", "a/b", "a\\\\b", "a\\\"b", "\\u0000", "\\n", "\x7f", "\xc2\x80",
                     "\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe0\xa0", "\xe2\x80\xae", "\xe2\x81\xa6"})
    reply(music + many(item + bad + "\"}", 1) + "}", false);
  reply(music + many(item + fullTitle + "x\"}", 1) + "}", false);
  reply(music + many(item + "x\"}", 5) + "}", false);
  reply(music + R"([{"id":1,"title":"ok","path":"extra"}]})", false);
  reply(music + R"([{"id":1,"title":"a","title":"b"}]})", false);
  reply(music + R"([{"id":0,"title":"a"}]})", false);
  reply(music + "null}", false);
  reply(hashes + many(digest, 6) + "}", false);
  reply(hashes + "[\"*\"]}", false);
  reply(R"({"v":1,"type":"library","status":"saved"})", false);
  reply(R"({"v":1,"type":"music","seq":1,"status":"invalid"})", false);
  reply(R"({"v":1,"type":"music","seq":1,"status":"playing","url":"extra"})", false);
  reply(R"({"v":1,"type":"music","seq":1,"status":"page","page":0,"more":1,"items":[]})", false);
  request(list); // The next good frame survives every rejection.

  auto start = [&]() {
    reply(R"({"v":1,"type":"music","seq":65535,"status":"playing"})");
    uart(R"({"v":1,"type":"tracks"})");
    assert(sent.find("Selected MP3") != string::npos);
    uart(R"({"v":1,"type":"begin","kind":"mp3","size":400123,"seek":true})");
    StaticJsonDocument<384> media;
    assert(!deserializeJson(media, sent) && media["type"] == "media" && Serial.log.empty());
    string url = media["url"].as<const char *>();
    const string host = "http://192.168.10.2:8788";
    assert(url.find(host + "/media/") == 0 && fc::hex(url.c_str() + host.size() + 7, 32));
    return url.substr(host.size());
  };
  auto &http = socketStub();
  request(play);
  string path = start();
  http.connect("GET " + path + " HTTP/1.1\r\nRange: bytes=262144-262146\r\n\r\n");
  fc::transfer.poll(true);
  assert(Serial.log.empty() && Serial1.log.find("audio_get") != string::npos);
  request(list);
  assert(http.connected);
  request(play);
  assert(!http.connected && !http.listening);
  const string chunk = R"({"v":1,"type":"chunk","offset":262144,"data":"YWJj","sha256":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"})";
  uart(chunk); // The response to the cancelled grant was already in flight.
  assert(Serial.log.empty() && Serial1.log.empty() && sent.empty());
  uart(R"({"v":1,"type":"abort"})");
  string replacement = start();
  assert(replacement != path);
  http.connect("GET " + path + " HTTP/1.1\r\n\r\n");
  fc::transfer.poll(true);
  assert(!http.connected && http.output.find("HTTP/1.1 404 ") == 0);
  http.connect("GET " + replacement + " HTTP/1.1\r\nRange: bytes=262144-262146\r\n\r\n");
  fc::transfer.poll(true);
  assert(Serial1.log.find("audio_get") != string::npos);
  uart(chunk);
  fc::transfer.poll(true);
  assert(http.output.find("HTTP/1.1 206 ") == 0 && http.output.substr(http.output.size() - 3) == "abc");
  assert(Serial.log.empty() && Serial1.log.empty());
  request(close);
  assert(!http.listening);
  reply(R"({"v":1,"type":"music","seq":3,"status":"closed"})");

  request(play);
  start();
  transport = "private-new-transport";
  tv(list);
  assert(!http.listening && Serial1.log.find("\"session\":42") < Serial1.log.find(list));
  assert(status(true) == 42);
  // A new receiver session with bytes ready to write still revokes the
  // old socket before another media poll, even without any TV feedback.
  request(play);
  path = start();
  http.connect("GET " + path + " HTTP/1.1\r\nRange: bytes=262144-262146\r\n\r\n");
  fc::transfer.poll(true);
  uart(chunk);
  app = "private-new-session";
  fc::run();
  assert(!http.listening && !http.connected && http.output.size() == http.output.find("\r\n\r\n") + 4);
  assert(status(true) == 43);
  assert(!status(false) && status(true) != 43);
  request(R"({"v":1,"type":"sd_offer","size":2,"sha256":)" + digest + "}", false);
  fc::capabilities();
  assert(sent.find("\"mode\":\"hybrid\"") != string::npos);
}
