#include "SdRelay.h"
#include <cassert>
#include <string>

int main() {
  fc::SdRelay sd;
  std::string hash(64, 'a');
  const std::string offer = R"({"v":1,"type":"sd_offer","size":242,"sha256":")" + hash + R"("})";
  auto get = [&](unsigned offset) {
    return R"({"v":1,"type":"sd_get","sha256":")" + hash + R"(","offset":)" +
           std::to_string(offset) + "}";
  };
  auto result = [&](const std::string &status) {
    return R"({"v":1,"type":"sd_result","sha256":")" + hash + R"(","status":")" + status + R"("})";
  };
  auto data = [](unsigned offset, const std::string &base64) {
    return R"({"v":1,"type":"sd_data","offset":)" + std::to_string(offset) +
           R"(,"data":")" + base64 + R"("})";
  };
  uint32_t now = 0;
  auto announce = [&](const std::string &json) {
    StaticJsonDocument<768> doc;
    assert(!deserializeJson(doc, json));
    return sd.offer(doc.as<JsonObjectConst>(), now);
  };
  std::string posted, uart;
  auto command = [&](const std::string &json, const std::string &reply = "") {
    posted.clear();
    uart.clear();
    StaticJsonDocument<768> doc;
    assert(!deserializeJson(doc, json));
    return sd.request(doc.as<JsonObjectConst>(), now, [&](const char *body, char *response) {
      posted = body;
      if (reply == "HTTP failure") return false;
      assert(reply.size() <= fc::limit);
      if (response) strcpy(response, reply.c_str());
      return true;
    }, [&](const char *frame) { uart = frame; });
  };
  assert(!command(get(0)) && posted.empty());
  assert(!announce(R"({"v":1,"type":"sd_offer","size":1,"sha256":"bad"})"));
  assert(!announce(R"({"v":1,"type":"sd_offer","size":16385,"sha256":")" + hash + R"("})"));
  assert(!announce(R"({"v":1,"type":"sd_offer","size":1,"sha256":")" + std::string(64,'A') + R"("})"));
  assert(announce(offer) && posted.empty() && uart.empty());
  assert(!command(get(1)) && posted.empty());
  assert(!command(result("installed")) && posted.empty());
  assert(!command(result("unknown")) && posted.empty());
  hash[0] = 'f';
  assert(!command(get(0)) && posted.empty());
  hash[0] = 'a';
  assert(!command(get(0), "HTTP failure") && uart.empty());
  assert(!command(get(0), data(1, "e30=")) && uart.empty());
  assert(!command(get(0), data(0, "e31=")) && uart.empty());
  assert(!command(get(0), data(0, "!!!!")) && uart.empty());
  assert(!command(get(0), data(0, std::string(324, 'A'))) && uart.empty());
  assert(!command(get(0), data(0, "e30=") + "\n" + offer) && uart.empty());
  const auto full = data(0, std::string(320, 'A'));
  assert(command(get(0), full) && posted == get(0) && uart == full);
  assert(announce(offer));  // a replay does not reset progress
  assert(!command(get(240), data(240, "AAAA")) && uart.empty());
  assert(command(get(240), data(240, "e30=")) && uart == data(240, "e30="));
  assert(command(result("installed")) && posted == result("installed") && uart.empty());
  assert(!command(get(0)) && posted.empty());

  assert(announce(offer));
  assert(command(result("rejected")) && posted == result("rejected"));
  assert(announce(offer));
  assert(command(result("failed")) && posted == result("failed"));
  now = UINT32_MAX - 1000;
  assert(announce(offer));
  now += 119999;
  assert(announce(offer));
  ++now;
  assert(!command(get(0)) && posted.empty());
  assert(announce(offer));
  sd.clear();
  assert(!command(get(0)) && posted.empty());

  // A full-size offer requires 68 complete chunks and a 64-byte tail.
  assert(announce(R"({"v":1,"type":"sd_offer","size":16384,"sha256":")" + hash + R"("})"));
  for (unsigned i = 0; i < 68; ++i) {
    auto packet = data(i * 240, std::string(320, 'A'));
    assert(command(get(i * 240), packet) && uart == packet);
  }
  assert(!command(result("installed")));
  assert(command(get(16320), data(16320, std::string(86, 'A') + "==")));
  assert(command(result("installed")));
}
