#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR >= 3
#define mbedtls_sha256_starts_ret mbedtls_sha256_starts
#define mbedtls_sha256_update_ret mbedtls_sha256_update
#define mbedtls_sha256_finish_ret mbedtls_sha256_finish
#endif
#include "Transfer.h"
extern "C" {
#include "client/transfer.h"
#include "client/wire.h"
}

// Exercise both production UART parsers, the HTTP server and the Flipper
// transfer code. Only the socket, clock, file and serial wires are simulated.
Radio WiFi;
uint32_t now;
static std::string toEsp, toFlipper, path;
static FcTransfer file;
static bool local;
static Socket &http = socketStub();
static uint32_t position, bytesRead;
static constexpr uint32_t length = 400123;

static std::string generated(uint32_t offset, size_t count) {
  std::string data;
  for (size_t i = 0; i < count; ++i, ++offset)
    data += char((offset * 2654435761u) >> 24);
  return data;
}
static bool seek(void *, uint32_t at) {
  assert(at < file.size);
  position = at;
  return true;
}
static bool readBytes(void *, uint8_t *bytes, size_t count) {
  assert(count && count <= FC_AUDIO_CHUNK && count <= file.size - position);
  memcpy(bytes, generated(position, count).data(), count);
  bytesRead += count;
  position += count;
  return true;
}
bool fc_write(FcClient *, const char *line, size_t size) {
  assert(toEsp.empty() && size <= fc::limit + 1);
  toEsp.assign(line, size);
  return true;
}
static Transfer bridge([](const char *line) {
  assert(toFlipper.empty()); // No second grant before the first reply.
  toFlipper = line;
}, [](const char *line) {
  StaticJsonDocument<384> doc;
  assert(!deserializeJson(doc, line) && doc.size() == 3 && doc["type"] == "media");
  std::string url = doc["url"].as<const char *>();
  std::string host = "http://192.168.10.2:8788";
  assert(url.find(host + "/media/") == 0);
  path = url.substr(host.size());
  assert(path.size() == 39 && fc::hex(path.c_str() + 7, 32));
  return true;
});

static void deliver() {
  fc::Lines wire;
  bool seen = false;
  for (char c : toEsp) wire.push(c, [&](char *line) {
    StaticJsonDocument<768> doc;
    assert(!seen && fc::parse(doc, line));
    seen = true;
    bridge.request(doc.as<JsonObjectConst>(), local, {2});
  });
  assert(seen);
  toEsp.clear();
}
static void reply() {
  FcReceiver rx{};
  for (char c : toFlipper) assert(!fc_receive(&rx, c));
  assert(fc_receive(&rx, '\n'));
  assert(fc_audio_get(&file, nullptr, now, &rx.event, seek, readBytes, nullptr));
  toFlipper.clear();
}
static void begin(uint32_t size = length) {
  position = bytesRead = 0;
  assert(fc_start_audio(&file, nullptr, now, size));
  deliver();
  bridge.poll(true);
  assert(http.listening && toFlipper.empty() && bytesRead == 0);
}
static void abortAudio() {
  assert(fc_command(nullptr, FcAbort));
  deliver();
  assert(!http.listening && !http.connected && toFlipper.empty());
}
static std::string get() { return "GET " + path + " HTTP/1.1\r\n"; }
static void request(const std::string &headers) {
  http.connect(get() + headers + "\r\n");
  bridge.poll(true);
}
static void drain(uint32_t first, uint32_t last, bool partial = true) {
  unsigned steps = 0;
  while (http.connected) {
    if (!toFlipper.empty()) {
      reply();
      deliver();
    }
    bridge.poll(true);
    assert(++steps < 100000);
  }
  assert(toFlipper.empty() && toEsp.empty());
  assert(http.output.find(partial ? "HTTP/1.1 206 " : "HTTP/1.1 200 ") == 0);
  if (partial)
    assert(http.output.find("Content-Range: bytes " + std::to_string(first) + "-" +
           std::to_string(last) + "/" + std::to_string(file.size) + "\r\n") != std::string::npos);
  size_t size = last - first + 1;
  assert(http.output.find("Content-Length: " + std::to_string(size) + "\r\n") != std::string::npos);
  assert(http.output.substr(http.output.find("\r\n\r\n") + 4) == generated(first, size));
}
static void range(const std::string &value, uint32_t first, uint32_t last) {
  uint32_t before = bytesRead;
  request("rAnGe:\t" + value + " \r\n");
  drain(first, last);
  assert(bytesRead - before == last - first + 1); // No scanning or over-read.
}

int main(int argc, char **argv) {
  local = argc == 1;
  assert(local || (argc == 2 && !strcmp(argv[1], "hybrid")));
  begin();
  http.connect(get() + "\r\n", {3});
  bridge.poll(true);
  assert(!http.connected && http.output.empty());
  http.connect("GET " + path + "/extra HTTP/1.1\r\n\r\n");
  bridge.poll(true);
  assert(!http.connected && http.output.find("HTTP/1.1 404 ") == 0);
  http.connect("HEAD " + path + " HTTP/1.0\r\nRange: bytes=999-\r\n\r\n");
  bridge.poll(true);
  assert(!http.connected && http.output.find("HTTP/1.1 200 ") == 0);
  assert(http.output.find("Content-Length: 400123\r\n") != std::string::npos);
  assert(http.output.size() == http.output.find("\r\n\r\n") + 4);
  for (auto value : {"", "bytes=-", "bytes=-0", "bytes=1-0", "bytes=400123-", "bytes=0--",
                     "other=1-2", "bytes=+1-3", "bytes=0-1,4-5", "bytes=4294967296-",
                     "bytes=0-4294967296", "bytes=1-2x", "bytes=1-2\r\nRANGE: bytes=2-3"}) {
    request(std::string("Range: ") + value + "\r\n");
    assert(!http.connected && http.output.find("HTTP/1.1 416 ") == 0);
    assert(http.output.find("Content-Range: bytes */400123\r\n") != std::string::npos);
  }
  request("Range : bytes=0-\r\n");
  assert(!http.connected && http.output.find("HTTP/1.1 400 ") == 0);
  request("Host: test\nRange: bytes=0-\r\n");
  assert(!http.connected && http.output.find("HTTP/1.1 400 ") == 0);
  request("X-Large: " + std::string(1600, 'x') + "\r\n");
  assert(!http.connected && http.output.find("HTTP/1.1 431 ") == 0);
  assert(toFlipper.empty() && bytesRead == 0);

  for (size_t limit : {0, 13}) {
    http.headerLimit = limit;
    request("Range: bytes=0-99\r\n");
    assert(!http.connected && http.output.size() == limit && toFlipper.empty() && !bytesRead);
  }
  http.headerLimit = 512;
  range("bytes=262144-300000", 262144, 300000);
  range("bytes=7-1006", 7, 1006);
  range("bytes=390000-", 390000, length - 1);
  range("BYTES=-512", length - 512, length - 1);
  range("bytes=400122-999999", length - 1, length - 1);
  range("bytes=0-0", 0, 0);

  // The TCP socket stops accepting bytes. The SD reader must also stop
  // within the ring budget, then resume on short writes across wraparound.
  http.writable = 0;
  uint32_t before = bytesRead;
  request("");
  while (!toFlipper.empty()) {
    reply();
    deliver();
    bridge.poll(true);
    assert(bytesRead - before <= fc::Ring::capacity);
  }
  assert(bytesRead - before > fc::Ring::capacity - FC_AUDIO_CHUNK);
  for (int i = 0; i < 10; ++i) bridge.poll(true);
  assert(toFlipper.empty());
  http.writable = 79;
  drain(0, length - 1, false);
  assert(bytesRead - before == length);

  // Reconnect while an old reply is in flight, then seek again after EOF.
  request("Range: bytes=300000-\r\n");
  reply();
  http.connected = false;
  request("Range: bytes=32-99\r\n");
  assert(toFlipper.empty());
  deliver();
  drain(32, 99);
  range("bytes=370000-", 370000, length - 1);
  range("bytes=2-37", 2, 37);

  // A slow TV drains the same buffered response for longer than the UART
  // watchdog. The URL must remain usable for 55 seconds after the last byte.
  http.writable = 0;
  request("Range: bytes=0-299\r\n");
  while (!toFlipper.empty()) {
    reply();
    deliver();
    bridge.poll(true);
  }
  http.writable = 100;
  for (int i = 0; i < 3; ++i) {
    now += 30001;
    bridge.poll(true);
    assert(toFlipper == R"({"v":1,"type":"audio_alive"})");
    toFlipper.clear();
    assert(http.listening && http.connected == (i < 2));
  }
  drain(0, 299);
  now += 54000;
  bridge.poll(true);
  assert(http.listening && toFlipper.find("audio_alive") != std::string::npos);
  toFlipper.clear();
  std::string old = path;
  now += 1001;
  bridge.poll(true);
  assert(!http.listening && toFlipper.find("audio_closed") != std::string::npos);
  toFlipper.clear();
  begin(268435456);
  assert(old != path);
  http.connect("GET " + old + " HTTP/1.1\r\n\r\n");
  bridge.poll(true);
  assert(!http.connected && http.output.find("HTTP/1.1 404 ") == 0);
  range("bytes=268435000-", 268435000, 268435455);
  request("");
  toFlipper.clear();
  abortAudio();

  for (int fault = 0; fault < 5; ++fault) {
    begin();
    request("Range: bytes=0-1\r\n");
    reply();
    if (fault == 0) {
      char &digit = toEsp.at(toEsp.find("sha256\":\"") + 9);
      digit = digit == '0' ? '1' : '0';
    }
    if (fault == 1) toEsp[toEsp.find("offset\":") + 8] = '1';
    if (fault == 2) toEsp.replace(toEsp.find("data\":\"") + 7, 4, "YQ==");
    if (fault < 3) deliver();
    else {
      toEsp.clear();
      now += 10001;
      bridge.poll(fault == 3); // Missing UART reply or TV session loss.
    }
    assert(!http.listening && !http.connected && toFlipper.find("error") != std::string::npos);
    assert(http.output.size() == http.output.find("\r\n\r\n") + 4);
    toFlipper.clear();
  }
}
