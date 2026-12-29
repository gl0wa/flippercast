#include "Protocol.h"
#include "Media.h"
#include <cassert>
#include <string>

int main() {
  fc::Lines frames;
  int valid = 0, invalid = 0;
  auto feed = [&](std::string bytes) {
    for (char c : bytes) frames.push(c, [&](char *line) {
      StaticJsonDocument<512> doc;
      if (fc::parse(doc, line)) ++valid;
      else ++invalid;
    });
  };
  std::string hello = R"({"v":1,"type":"status"})";
  feed(hello + "\r\n" + hello + "\n");
  feed(std::string(512, 'x') + hello + "\n" + hello + "\n");
  feed(hello + hello + "\n" + hello + "junk\n" + hello + char(0) + "\n");
  feed("{\"v\":2,\"type\":\"status\"}\n{\"v\":1,\"type\":\"ok\\u0000bad\"}\n");
  assert(valid == 3 && invalid == 6);
  assert(fc::key("ok") && !fc::key("OK") && !fc::key("reset"));

  fc::Settings settings{};
  StaticJsonDocument<1024> doc;
  auto provision = [&](const char *json) {
    assert(!deserializeJson(doc, json));
    return settings.read(doc.as<JsonObjectConst>());
  };
  assert(provision(R"({"ssid":"demo","password":"example!","mode":"local","host":"192.168.10.2"})"));
  assert(settings.local());
  assert(!provision(R"({"ssid":"demo","password":"","mode":"local","host":"8.8.8.8"})"));
  assert(!provision(R"({"ssid":"demo","password":"","mode":"local","host":"10.0.0.999"})"));
  assert(!provision(R"({"ssid":"demo","password":"","appId":"12345678"})"));
  assert(!provision(R"({"ssid":"demo","password":"","appId":"12345678","unverified":"true"})"));
  assert(provision(R"({"ssid":"demo","password":"","appId":"1234abcd","unverified":true})"));
  assert(!settings.local());
  assert(!provision(R"({"ssid":"demo","password":"short","appId":"1234abcd","unverified":true})"));
  assert(!provision(R"({"ssid":"demo\u0000bad","password":"","appId":"1234abcd","unverified":true})"));

  fc::Survey survey;
  survey.add(1, -70);
  survey.add(1, -51);
  survey.add(6, -68);
  survey.add(15, -90);
  survey.add(0, -70);
  doc.clear();
  survey.write(doc.to<JsonArray>());
  std::string json;
  serializeJson(doc, json);
  assert(json == "[[1,2,-51],[6,1,-68]]");

  fc::Ring ring;
  assert(ring.start(50000));
  uint8_t bytes[256]{};
  for (int i = 0; i < 64; ++i) assert(ring.append(bytes, sizeof bytes));
  assert(!ring.append(bytes, 1));
  assert(!ring.seek(20000, 49999));
  assert(!ring.seek(0, 50000));
  ring.cursor += 256;
  bytes[0] = 77;
  assert(ring.append(bytes, sizeof bytes));
  assert(!ring.seek(0, 49999));
  assert(ring.seek(16384, 16398));
  assert(*ring.next() == 77 && ring.available() == 15);
  ring.clear();
  assert(!ring.append(bytes, 1));
}
