#include "SdRelay.h"
#include <algorithm>
#include <cassert>
#include <string>

extern "C" {
#include "client/wire.h"
#include "example/demo.h"
#include "launcher/inbox.h"
}

// Use the production Flipper UART encoder, parser, inbox and package checks.
// Simulate only the serial wiring and Android HTTP endpoint, with no SD writes.
static std::string outbound;
bool fc_write(FcClient *, const char *line, size_t length) {
  outbound.assign(line, length);
  return true;
}

static void roundTrip(const std::string &package) {
  fc::SdRelay relay;
  FcInbox inbox{};
  FcReceiver rx{};
  FcPackage parsed{};
  uint8_t bytes[FC_PACKAGE_MAX];
  char scratch[FC_PACKAGE_MAX + 1], hash[65];
  SHA256_CTX ctx;
  sha256_init(&ctx);
  sha256_update(&ctx, (const uint8_t *)package.data(), package.size());
  fc_hash_finish(&ctx, hash);

  auto receive = [&](const char *line) {
    for (; *line; ++line) assert(!fc_receive(&rx, *line));
    assert(fc_receive(&rx, '\n'));
  };
  char offer[160];
  snprintf(offer, sizeof offer, R"({"v":1,"type":"sd_offer","size":%zu,"sha256":"%s"})",
           package.size(), hash);
  StaticJsonDocument<768> doc;
  assert(!deserializeJson(doc, offer));
  assert(relay.offer(doc.as<JsonObjectConst>(), 0));
  std::string announcement;
  serializeJson(doc, announcement);
  receive(announcement.c_str());
  outbound.clear();
  assert(fc_offer(&inbox, &rx.event, 0));
  assert(outbound.empty());
  assert(fc_download(&inbox, nullptr, bytes, sizeof bytes, 1));

  auto post = [&](const char *body, char *response) {
    assert(outbound == std::string(body) + "\n");
    if (!response) return outbound.find("\"installed\"") != std::string::npos;
    size_t offset = inbox.offset;
    size_t length = 0;
    uint8_t encoded[321];
    assert(mbedtls_base64_encode(encoded, sizeof encoded, &length,
                                 (const uint8_t *)package.data() + offset,
                                 std::min(size_t(240), package.size() - offset)) == 0);
    snprintf(response, fc::limit + 1, R"({"v":1,"type":"sd_data","offset":%zu,"data":"%s"})",
             offset, (const char *)encoded);
    return true;
  };
  auto write = [&](const char *line) {
    receive(line);
    assert(fc_data(&inbox, nullptr, &rx.event, 2));
  };
  while (inbox.offset < inbox.size) {
    size_t before = inbox.offset;
    assert(!deserializeJson(doc, outbound));
    assert(relay.request(doc.as<JsonObjectConst>(), 2, post, write));
    assert(inbox.offset > before);
  }
  assert(fc_verify_offer(&inbox, &parsed, scratch, sizeof scratch));
  assert(!memcmp(bytes, package.data(), package.size()));
  assert(fc_sd_result(nullptr, hash, FcInstalledResult));
  assert(!deserializeJson(doc, outbound));
  assert(relay.request(doc.as<JsonObjectConst>(), 3, post, write));
}

int main() {
  std::string package(demo);
  roundTrip(package);
  package.resize(FC_PACKAGE_MAX, ' ');
  roundTrip(package);
}
