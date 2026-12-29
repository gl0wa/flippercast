#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR >= 3
#define mbedtls_sha256_starts_ret mbedtls_sha256_starts
#define mbedtls_sha256_update_ret mbedtls_sha256_update
#define mbedtls_sha256_finish_ret mbedtls_sha256_finish
#endif
#include "Transfer.h"
#include <cassert>
#include <string>

String MediaServer::start(size_t size, IPAddress) {
  assert(ring.start(size));
  return "local";
}
void MediaServer::close() { ring.clear(); }
void MediaServer::poll() {}

int main() {
  static std::string response, sent;
  Transfer tx([](const char *line) { response = line; },
              [](const char *line) { sent = line; return true; });
  auto push = [&](const char *json, bool local = true) {
    response.clear();
    StaticJsonDocument<1024> doc;
    assert(!deserializeJson(doc, json));
    tx.request(doc.as<JsonObjectConst>(), local, {});
  };
  auto receipt = [&](const char *json) {
    StaticJsonDocument<256> doc;
    assert(!deserializeJson(doc, json));
    tx.receipt(doc.as<JsonObjectConst>());
  };
  const char *begin = R"({"type":"begin","kind":"package","size":2,"sha256":"44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"})";
  const char *chunk = R"({"type":"chunk","offset":0,"data":"e30="})";
  const char *end = R"({"type":"end"})";
  push(begin);
  assert(response == R"({"v":1,"type":"ack","offset":0})");
  push(chunk);
  assert(response == R"({"v":1,"type":"ack","offset":2})");
  push(end);
  assert(sent == R"({"v":1,"type":"package","raw":"{}"})");
  assert(response == R"({"v":1,"type":"done"})");
  push(begin);
  push(R"({"type":"chunk","offset":1,"data":"e30="})");
  assert(response.find("error") != std::string::npos);
  push(begin);
  push(R"({"type":"chunk","offset":0,"data":"W10="})");
  push(end);
  assert(response.find("error") != std::string::npos);
  push(begin, false);
  assert(response.empty());
  receipt(R"({"type":"ack","offset":0})");
  push(chunk, false);
  assert(response.empty() && sent.find("e30=") != std::string::npos);
  receipt(R"({"type":"ack","offset":2})");
  push(end, false);
  assert(response.empty());
  receipt(R"({"type":"done"})");
  assert(response.find("done") != std::string::npos);
  push(begin, false);
  tx.poll(false);
  assert(response.find("error") != std::string::npos && sent.find("abort") != std::string::npos);
  push(begin, false);
  now = 11000;
  tx.poll(true);
  assert(response.find("error") != std::string::npos);
  push(R"({"type":"begin","kind":"mp3","size":2})");
  assert(sent.find("media") != std::string::npos);
  push(chunk);
  push(R"({"type":"end","sha256":"44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"})");
  assert(response.find("done") != std::string::npos);
}
