#include "MediaServer.h"
#include <lwip/sockets.h>

String MediaServer::start(size_t length, IPAddress peer) {
  close();
  if (!ring.start(length)) return "";
  tv = peer;
  uint8_t random[16];
  esp_fill_random(random, sizeof random);
  path = "/media/";
  for (auto byte : random) {
    char hex[3];
    snprintf(hex, sizeof hex, "%02x", byte);
    path += hex;
  }
  if (path.length() != 39) { close(); return ""; }
  server.begin();
  if (!server) { close(); return ""; }
  touched = millis();
  return "http://" + WiFi.localIP().toString() + ":8788" + path;
}

void MediaServer::close() {
  client.stop();
  if (!path.isEmpty()) server.end();
  header.clear();
  path.clear();
  ring.clear();
}

void MediaServer::reject(const char *reason) {
  client.printf("HTTP/1.1 %s\r\nConnection: close\r\nContent-Length: 0\r\n\r\n", reason);
  client.stop();
}

void MediaServer::respond() {
  const bool head = header.startsWith("HEAD ");
  if (!header.startsWith((head ? "HEAD " : "GET ") + path + " HTTP/1."))
    return reject("404 Not Found");
  header.toLowerCase();
  int range = header.indexOf("\r\nrange:");
  size_t start = 0, last = ring.total - 1;
  if (range >= 0) {
    String value = header.substring(range + 8, header.indexOf('\r', range + 8));
    value.trim();
    const int split = value.indexOf('-');
    const char *numbers = "0123456789";
    if (!value.startsWith("bytes=") || split <= 6 || value.length() > 28 ||
        strspn(value.c_str() + 6, numbers) != size_t(split - 6) ||
        strspn(value.c_str() + split + 1, numbers) != value.length() - split - 1)
      return reject("416 Range Not Satisfiable");
    start = strtoul(value.c_str() + 6, nullptr, 10);
    if (value.length() > unsigned(split + 1))
      last = std::min(last, size_t(strtoul(value.c_str() + split + 1, nullptr, 10)));
  }
  if (!head && !ring.seek(start, last)) return reject("416 Range Not Satisfiable");
  if (head) { start = 0; last = ring.total - 1; range = -1; }
  client.print(range < 0 ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 206 Partial Content\r\n");
  if (range >= 0)
    client.printf("Content-Range: bytes %u-%u/%u\r\n", start, last, ring.total);
  client.printf("Content-Length: %u\r\nContent-Type: audio/mpeg\r\nAccept-Ranges: bytes\r\n"
                "Cache-Control: no-store\r\nConnection: close\r\n\r\n", last + 1 - start);
  if (head) client.stop();
  else streaming = true;
  touched = millis();
}

// One client, one bounded header and at most one nonblocking write per loop.
void MediaServer::poll() {
  if (path.isEmpty()) return;
  if (millis() - touched > 55000) return close();
  if (!client.connected()) {
    client = server.available();
    if (!client) return;
    if (client.remoteIP() != tv) return client.stop();
    header.clear();
    streaming = false;
    opened = millis();
  }
  if (!streaming) {
    if (millis() - opened > 2500) return client.stop();
    while (client.available()) {
      if (header.length() >= 1536) return reject("431 Request Header Fields Too Large");
      int c = client.read();
      if (c <= 0 || !header.concat(char(c))) return client.stop();
      if (header.endsWith("\r\n\r\n")) return respond();
    }
    return;
  }
  size_t available = ring.available();
  if (!available) return;
  int written = ::send(client.fd(), ring.next(), std::min(size_t(1460), available), MSG_DONTWAIT);
  if (written > 0) {
    ring.cursor += written;
    touched = millis();
    if (ring.cursor == ring.end) client.stop();
  } else if (errno != EAGAIN && errno != EWOULDBLOCK) client.stop();
}
