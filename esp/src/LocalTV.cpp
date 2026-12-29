#include "LocalTV.h"
#include <HTTPClient.h>
#include "Protocol.h"

int LocalTV::post(const char *path, const char *body, String *reply) {
  WiFiClient socket;
  HTTPClient http;
  if (!http.begin(socket, host, 8787, path)) return -1;
  http.setConnectTimeout(1200);
  http.setTimeout(1500);
  http.setReuse(false);
  http.addHeader("Content-Type", "application/json");
  if (token.length()) http.addHeader("Authorization", "Bearer " + token);
  int result = http.POST((uint8_t *)body, strlen(body));
  if (result == 401) token.clear();
  if (reply && (result == 200 || result == 202)) {
    if (http.getSize() <= 0 || http.getSize() > int(fc::limit)) return -1;
    *reply = http.getString();
    if (reply->length() != size_t(http.getSize())) return -1;
  }
  http.end();
  return result;
}

String LocalTV::pair(const char *code) {
  if (playing() || pending() || strlen(code) != 6 || strspn(code, "0123456789") != 6) return "";
  token.clear();
  String body = String("{\"name\":\"FlipperCast\",\"code\":\"") + code + "\"}";
  String reply;
  StaticJsonDocument<384> doc;
  if (post("/api/pair", body.c_str(), &reply) != 202 || deserializeJson(doc, reply) ||
      !fc::hex(doc["ticket"] | "", 32)) return "";
  ticket = doc["ticket"].as<const char *>();
  started = last = millis();
  return ticket.substring(0, 6);
}

bool LocalTV::poll(void (*onMessage)(const uint8_t *, size_t)) {
  if (millis() - last < 1500) return true;
  last = millis();
  if (!pending()) {
    if (!playing()) {
      token.clear();
      return true;
    }
    String reply;
    int status = post("/api/poll", "{}", &reply);
    if (status == 200) onMessage((const uint8_t *)reply.c_str(), reply.length());
    // Back off on transport failure so a missing TV cannot block every iteration.
    if (status < 0) last = millis();
    return status != 401;
  }
  String body = "{\"ticket\":\"" + ticket + "\"}";
  String reply;
  int status = millis() - started < 60000 ? post("/api/status", body.c_str(), &reply) : -1;
  if (status == 202) return true;
  ticket.clear();
  StaticJsonDocument<384> doc;
  if (status != 200 || deserializeJson(doc, reply) || !fc::hex(doc["token"] | "", 32)) return false;
  token = doc["token"].as<const char *>();
  started = millis();
  return true;
}

bool LocalTV::send(const char *body, String *reply) {
  return playing() && post("/api/message", body, reply) == 200;
}

bool LocalTV::stop() {
  ticket.clear();
  bool ok = !playing() || post("/api/revoke", "{}") == 200;
  token.clear();
  return ok;
}
