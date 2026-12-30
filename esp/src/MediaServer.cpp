#include "MediaServer.h"
#include <lwip/sockets.h>

String MediaServer::start(size_t length, IPAddress peer, bool pull) {
  close();
  seekable = pull;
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
  streaming = false;
  client.stop();
  if (!path.isEmpty()) server.end();
  header.clear();
  path.clear();
  ring.clear();
}

void MediaServer::reject(const char *reason) {
  client.printf("HTTP/1.1 %s\r\n", reason);
  if (!strncmp(reason, "416 ", 4)) client.printf("Content-Range: bytes */%zu\r\n", ring.total);
  client.print("Connection: close\r\nContent-Length: 0\r\n\r\n");
  client.stop();
}

// Parse the bounded header in place without allocating substrings. Reject
// overflow explicitly so host and 32-bit device interpret the same bytes.
static bool decimal(const char *&p, const char *end, size_t &n) {
  n = 0;
  if (p == end || *p < '0' || *p > '9') return false;
  while (p < end && *p >= '0' && *p <= '9') {
    unsigned digit = *p++ - '0';
    if (n > (UINT32_MAX - digit) / 10) return false;
    n = 10 * n + digit;
  }
  return true;
}

static bool byteRange(const char *p, const char *end, size_t total, size_t &start, size_t &last) {
  while (p < end && (*p == ' ' || *p == '\t')) ++p;
  while (p < end && (end[-1] == ' ' || end[-1] == '\t')) --end;
  if (end - p < 8 || strncasecmp(p, "bytes=", 6)) return false;
  p += 6;
  if (*p == '-') {
    size_t suffix;
    ++p;
    if (!decimal(p, end, suffix) || !suffix || p != end) return false;
    start = total - std::min(total, suffix);
    return true;
  }
  if (!decimal(p, end, start) || start >= total || p == end || *p++ != '-') return false;
  if (p == end) return true;
  size_t requested;
  if (!decimal(p, end, requested) || p != end || requested < start) return false;
  last = std::min(last, requested);
  return true;
}

void MediaServer::respond() {
  const char *line = header.c_str();
  const bool head = !strncmp(line, "HEAD ", 5);
  if (!head && strncmp(line, "GET ", 4)) return reject("404 Not Found");
  line += head ? 5 : 4;
  if (strncmp(line, path.c_str(), path.length())) return reject("404 Not Found");
  line += path.length();
  constexpr size_t versionLength = sizeof(" HTTP/1.1\r\n") - 1;
  if (strncmp(line, " HTTP/1.0\r\n", versionLength) &&
      strncmp(line, " HTTP/1.1\r\n", versionLength))
    return reject("404 Not Found");

  size_t start = 0, last = ring.total - 1;
  bool range = false;
  const char *fieldChars =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~";
  for (line += versionLength; *line != '\r';) {
    const char *end = strstr(line, "\r\n");
    const char *colon = strchr(line, ':');
    if (!end || !colon || colon == line || colon >= end ||
        line + strspn(line, fieldChars) != colon)
      return reject("400 Bad Request");
    if (!head && colon - line == 5 && !strncasecmp(line, "range", 5)) {
      if (range || !byteRange(colon + 1, end, ring.total, start, last))
        return reject("416 Range Not Satisfiable");
      range = true;
    }
    line = end + 2;
  }
  if (!head && !ring.seek(start, last, seekable)) return reject("416 Range Not Satisfiable");
  char contentRange[80] = {};
  if (range)
    snprintf(contentRange, sizeof contentRange, "Content-Range: bytes %zu-%zu/%zu\r\n",
             start, last, ring.total);
  char response[256];
  int size = snprintf(response, sizeof response,
                      "HTTP/1.1 %s\r\n%sContent-Length: %zu\r\nContent-Type: audio/mpeg\r\n"
                      "Accept-Ranges: bytes\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",
                      range ? "206 Partial Content" : "200 OK", contentRange, last + 1 - start);
  if (size <= 0 || size_t(size) >= sizeof response || client.print(response) != size_t(size))
    return client.stop();
  if (head) client.stop();
  else streaming = true;
  touched = millis();
}

// One client, one bounded header and at most one nonblocking write per loop.
void MediaServer::poll() {
  if (path.isEmpty()) return;
  if (millis() - touched > 55000) return close();
  if (!client.connected()) {
    streaming = false;
    client = server.available();
    if (!client) return;
    if (client.remoteIP() != tv) return client.stop();
    header.clear();
    opened = millis();
  }
  if (!streaming) {
    if (millis() - opened > 2500) return client.stop();
    while (client.available()) {
      if (header.length() >= 1536) return reject("431 Request Header Fields Too Large");
      int c = client.read();
      if (c <= 0) return client.stop();
      const bool cr = header.endsWith("\r");
      if ((c == '\n') != cr || (c < 32 && c != '\t' && c != '\r' && c != '\n') || c == 127)
        return reject("400 Bad Request");
      if (!header.concat(char(c))) return client.stop();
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
    if (ring.cursor != ring.end) return;
  } else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
  streaming = false;
  client.stop();
}
