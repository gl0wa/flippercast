#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR >= 3
#define mbedtls_sha256_starts_ret mbedtls_sha256_starts
#define mbedtls_sha256_update_ret mbedtls_sha256_update
#define mbedtls_sha256_finish_ret mbedtls_sha256_finish
#endif
#include "Transfer.h"
#include <cassert>
#include <string>

Radio WiFi;
uint32_t now;

int main() {
  static std::string response, sent;
  Transfer tx([](const char *line) { response = line; },
              [](const char *line) { sent = line; return true; });
  auto push = [&](const char *json) {
    response.clear();
    StaticJsonDocument<1024> doc;
    assert(!deserializeJson(doc, json));
    tx.request(doc.as<JsonObjectConst>(), {});
  };
  auto receipt = [&](const char *json) {
    StaticJsonDocument<256> doc;
    assert(!deserializeJson(doc, json));
    tx.receipt(doc.as<JsonObjectConst>());
  };
  const char *begin = R"({"type":"begin","kind":"package","size":2,"sha256":"44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"})";
  const char *chunk = R"({"type":"chunk","offset":0,"data":"e30="})";
  const char *end = R"({"type":"end"})";
  auto start = [&]() {
    push(begin);
    assert(response.empty() && sent.find(R"("type":"begin")") != std::string::npos);
    receipt(R"({"type":"ack","offset":0})");
    assert(response == R"({"v":1,"type":"ack","offset":0})");
  };
  auto failed = [&]() {
    assert(response.find("error") != std::string::npos && sent.find("abort") != std::string::npos);
  };
  start();
  push(chunk);
  assert(response.empty() && sent.find("e30=") != std::string::npos);
  receipt(R"({"type":"ack","offset":2})");
  assert(response == R"({"v":1,"type":"ack","offset":2})");
  push(end);
  assert(response.empty() && sent == R"({"v":1,"type":"end"})");
  receipt(R"({"type":"done"})");
  assert(response == R"({"v":1,"type":"done"})");
  push(begin);
  push(chunk); // No receiver ack yet.
  failed();
  start();
  push(R"({"type":"chunk","offset":1,"data":"e30="})");
  failed();
  start();
  push(chunk);
  receipt(R"({"type":"ack","offset":1})");
  failed();
  start();
  push(R"({"type":"chunk","offset":0,"data":"W10="})");
  receipt(R"({"type":"ack","offset":2})");
  push(end); // Hash mismatch despite valid receiver acknowledgements.
  failed();
  push(begin);
  tx.poll(false);
  assert(response.find("error") != std::string::npos && sent.find("abort") != std::string::npos);
  push(begin);
  now = 11000;
  tx.poll(true);
  assert(response.find("error") != std::string::npos);
  push(R"({"type":"begin","kind":"mp3","size":2})");
  assert(sent.find("media") != std::string::npos);
  push(chunk);
  push(R"({"type":"end","sha256":"44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"})");
  assert(response.find("done") != std::string::npos);
}
