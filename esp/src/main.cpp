#include "Bridge.h"
#include <Preferences.h>
#include <esp_wifi.h>
#include "Transfer.h"
#include "Catalog.h"
#include "SdRelay.h"
#ifdef ATOMCAST_BLE
#include "BlePad.h"
#include "BlePadEvents.h"
#endif

SET_LOOP_TASK_STACK_SIZE(12288);

namespace fc {
#ifdef FC_UART0
HardwareSerial &uart = Serial0;
#else
HardwareSerial &uart = Serial1;
#endif
Settings settings{};
bool configured = false;
static Lines usbLines, uartLines;
static Preferences store;
static void flipperOnly(const char *line);
static Transfer transfer(flipperOnly, send);
static uint32_t session;
static SdRelay sd;
static bool scanning, sendCapabilities;
static uint32_t lastRemoteScan;
static uint32_t scanStarted;

// Arduino's event handler drains the IDF records on SCAN_DONE. Use only
// that result store, even when starting the scan ourselves to initialize
// all IDF timing fields. Never send SSIDs, BSSIDs, or captured frames.
static void scan() {
  if (scanning) return error("busy");
  if (!WiFi.isConnected()) return error("offline");
  WiFi.scanDelete();
  wifi_scan_config_t config{};
  config.show_hidden = true;
  config.scan_type = WIFI_SCAN_TYPE_PASSIVE;
  config.scan_time.passive = 180;
  config.home_chan_dwell_time = 40;
  esp_err_t result = esp_wifi_scan_start(&config, false);
  if (result != ESP_OK) return error(result == ESP_ERR_WIFI_STATE ? "busy" : "scan_failed");
  scanStarted = millis();
  scanning = true;
}

static void capabilities() {
#if CONFIG_IDF_TARGET_ESP32S2
  const char *board = "esp32-s2";
#elif CONFIG_IDF_TARGET_ESP32S3
  const char *board = "esp32-s3";
#elif CONFIG_IDF_TARGET_ESP32C3
  const char *board = "esp32-c3";
#else
  const char *board = "esp32";
#endif
  char msg[320];
  snprintf(msg, sizeof msg,
      R"({"v":1,"type":"capabilities","capabilities":{"schemaVersion":"1.0.0","runtime":"1.0.0","sdk":"1.0.0","board":"%s","mode":"%s","permissions":["signal.wifi","signal.subghz","player.sd","controller.input"]}})",
      board, settings.local() ? "local" : "hybrid");
  send(msg);
}
static const char *lastTV, *lastBLE;
static bool lastNetwork;

static void flipperOnly(const char *line) {
  uart.print(line);
  uart.print('\n');
}

void output(const char *line) {
  flipperOnly(line);
  if (Serial) Serial.println(line);
}

void event(const JsonDocument &doc, bool forward) {
  char line[limit + 1];
  if (doc.overflowed() || measureJson(doc) > limit) return;
  serializeJson(doc, line);
  // Only bridge-generated diagnostics may reach the USB console. TV
  // feedback, discovery labels, pairing tickets and transfer events stay private.
  if (doc["type"] == "status" || doc["type"] == "error" || doc["type"] == "discovered")
    output(line);
  else flipperOnly(line);
  if (forward && playing() && !send(line)) error("send");
}

void error(const char *code) {
  StaticJsonDocument<192> doc;
  doc["v"] = 1;
  doc["type"] = "error";
  doc["code"] = code;
  doc["message"] = code;
  event(doc);
}

static const char *ble() {
#ifdef ATOMCAST_BLE
  return blePadStatus();
#else
  return "unavailable";
#endif
}

static void publishStatus(bool notifyTV) {
  uint32_t next = connectedSession();
  if (next != session) {
    if (session) {
      transfer.poll(false);
      sd.clear();
    }
    session = next;
  }
  StaticJsonDocument<JSON_OBJECT_SIZE(15)> doc;
  doc["v"] = 1;
  doc["type"] = "status";
  doc["bridge"] = "flippercast";
  doc["wifi"] = lastNetwork = WiFi.isConnected();
  doc["configured"] = configured;
  doc["mode"] = !configured ? "setup" : settings.local() ? "local" : "hybrid";
  doc["cast"] = lastTV = tvState();
  doc["playing"] = session != 0;
  doc["session"] = session;
  doc["ble"] = lastBLE = ble();
  doc["heap"] = ESP.getFreeHeap();
  doc["minHeap"] = ESP.getMinFreeHeap();
  doc["largest"] = ESP.getMaxAllocHeap();
  doc["psram"] = ESP.getPsramSize();
  doc["stack"] = uxTaskGetStackHighWaterMark(nullptr);
  event(doc);
  if (notifyTV && session) {
    char message[96];
    snprintf(message, sizeof message, R"({"v":1,"type":"status","ble":"%s"})", lastBLE);
    send(message);
  }
}

void status() { publishStatus(true); }

void feedback(const uint8_t *bytes, size_t length) {
  if (length > limit || !playing()) return;
  // A launch or reconnect and its first request can arrive in one Cast
  // poll. Announce the consent boundary before forwarding that request.
  if (connectedSession() != session) publishStatus(false);
  char line[limit + 1];
  memcpy(line, bytes, length);
  line[length] = 0;
  StaticJsonDocument<640> doc;
  if (memchr(line, 0, length) || !parse(doc, line)) return;
  auto type = doc["type"];
  if (type == "request") {
    if (!text(doc["action"], 1, 24)) return;
    if (doc["action"] == "music" || doc["action"] == "library") {
      char out[catalog::maxBytes + 1];
      if (settings.local() || !catalog::request(doc.as<JsonObjectConst>()) ||
          !catalog::encode(doc, bytes, length, out)) return;
      if (doc["action"] == "music" && doc["command"] != "list") transfer.stopAudio();
      return flipperOnly(out);
    }
  }
  if (type == "sd_offer" && settings.local() && playing()) {
    if (!sd.offer(doc.as<JsonObjectConst>(), millis())) return error("sd_transfer");
    char offer[160];
    if (measureJson(doc) >= sizeof offer) return error("sd_transfer");
    serializeJson(doc, offer);
    return flipperOnly(offer);
  }
  if (type == "ack" || type == "done" || type == "error") transfer.receipt(doc.as<JsonObjectConst>());
  else if (type == "ready" || type == "request" || type == "state") {
    if (type == "ready") sendCapabilities = true;
    if (type == "request" && doc["action"] == "scan" && doc["band"] == "wifi" &&
        !scanning && (!lastRemoteScan || millis() - lastRemoteScan > 5000)) {
      lastRemoteScan = millis();
      scan();
    }
    event(doc);
  }
}

static void pollScan() {
  if (!scanning) return;
  int count = WiFi.scanComplete();
  if (count < 0 && millis() - scanStarted < 9000) return;
  scanning = false;
  if (count < 0) {
    esp_wifi_scan_stop();
    WiFi.scanDelete();
    return error("scan_timeout");
  }
  Survey survey;
  for (int i = 0; i < count && i < 255; ++i) survey.add(WiFi.channel(i), WiFi.RSSI(i));
  WiFi.scanDelete();
  StaticJsonDocument<1536> doc;
  doc["v"] = 1;
  doc["type"] = "signal";
  doc["band"] = "wifi";
  doc["ms"] = millis();
  survey.write(doc.createNestedArray("channels"));
  event(doc, true);
}

#ifdef ATOMCAST_BLE
static void pollPad() {
  static uint32_t last;
  static BlePadEvents events;
  const uint32_t now = millis();
  if (now - last < (settings.local() ? 100u : 25u)) return;
  last = now;
  StaticJsonDocument<320> doc;
  if (events.update(now, playing(), blePadRead(), doc)) event(doc, true);
}
#endif

static void saveAndRestart(const Settings &next) {
  if (store.putBytes("setup", &next, sizeof next) != sizeof next) return error("nvs");
  Serial.println(R"({"v":1,"type":"saved"})");
  Serial.flush();
  delay(300);
  ESP.restart();
}

static void handle(char *line, bool usb) {
  StaticJsonDocument<768> doc;
  if (!line) return error("frame");
  size_t length = strlen(line);
  if (length > limit) return error("frame");
  char decoded[limit + 1];
  memcpy(decoded, line, length + 1);
  if (!parse(doc, decoded)) return error("frame");
  auto obj = doc.as<JsonObjectConst>();
  auto type = obj["type"];
  if (type == "status") return status();
  if (type == "music" || type == "library") {
    char out[catalog::maxBytes + 1];
    if (usb || settings.local() || !session || session != connectedSession() ||
        !catalog::reply(obj) ||
        !catalog::encode(doc, reinterpret_cast<const uint8_t *>(line), length, out)) return;
    if (!send(out)) error("send");
    return;
  }
  if (type == "provision" && usb) {
    Settings next{};
    if (!next.read(obj)) return error("settings");
    return saveAndRestart(next);
  }
  if (type == "mode" && !usb) {
    if (!configured || !obj["confirm"].is<bool>() || !obj["confirm"].as<bool>() ||
        !text(obj["mode"], 5, 6)) return error("settings");
    if (strcmp(tvState(), "idle") && strcmp(tvState(), "local")) return error("busy");
    Settings next = settings;
    if (!next.switchTo(obj["mode"].as<const char *>())) return error("USB setup needed");
    output(R"({"v":1,"type":"restarting"})");
    return saveAndRestart(next);
  }
  if (type == "sd_get" || type == "sd_result") {
    if (usb || !settings.local() || !playing() || !sd.request(obj, millis(), postSd, flipperOnly))
      return error("sd_transfer");
    return;
  }
  if (type == "input") {
    const char *name = obj["key"] | "";
    if (!text(obj["key"], 1, 10) || !key(name)) return error("key");
    char msg[72];
    snprintf(msg, sizeof msg, R"({"v":1,"type":"input","key":"%s"})", name);
    if (!send(msg)) error("not_connected");
  } else if (type == "discover" || type == "launch" || type == "stop" || type == "local") {
    commandTV(obj);
  } else if (type == "begin" || type == "chunk" || type == "end" || type == "abort") {
    if (!playing() && type != "abort") return error("not_connected");
    transfer.request(obj, settings.local(), target());
  } else if (type == "scan") {
    scan();
  } else if (type == "signal" && obj["band"] == "subghz") {
    if (!obj["rssi"].is<int>() || obj["rssi"] < -140 || obj["rssi"] > 0 ||
        !obj["frequency"].is<uint32_t>() || obj["frequency"] < 300000000 ||
        obj["frequency"] > 928000000) return error("sample");
    char msg[140];
    snprintf(msg, sizeof msg, R"({"v":1,"type":"signal","band":"subghz","frequency":%u,"rssi":%d,"ms":%lu})",
             obj["frequency"].as<unsigned>(), obj["rssi"].as<int>(), static_cast<unsigned long>(millis()));
    if (!send(msg)) error("send");
  } else if (type == "tracks") {
    if (!send(R"({"v":1,"type":"tracks","tracks":[{"id":"selected","title":"Selected MP3"}]})"))
      error("send");
  } else if (type == "pair" || type == "cancel" || type == "forget") {
#ifdef ATOMCAST_BLE
    if (type == "cancel") blePadCancel();
    else if (type == "forget") blePadForget();
    else if (!blePadPair()) return error("busy");
    status();
#else
    error("no_ble");
#endif
  } else error("command");
}

void begin() {
  Serial.begin(115200);
  uart.setRxBufferSize(2048);
  uart.begin(115200, SERIAL_8N1, FC_RX, FC_TX);
  configured = store.begin("flippercast") && store.getBytesLength("setup") == sizeof settings &&
      store.getBytes("setup", &settings, sizeof settings) == sizeof settings && settings.valid();
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
#ifdef ATOMCAST_BLE
  WiFi.setSleep(true);
  blePadBegin();
#else
  WiFi.setSleep(false);
#endif
  if (configured) {
    beginTV();
    WiFi.setAutoReconnect(true);
    WiFi.begin(settings.ssid, settings.password);
  }
  status();
}

void run() {
  static bool active = false;
  pollTV();
  if (playing() && (!active || sendCapabilities)) {
    capabilities();
    sendCapabilities = false;
  }
  active = playing();
  if (!active) sd.clear();
  // Revoke the previous stream before polling the HTTP socket, even when
  // Cast switched transports without an intervening disconnected poll.
  if (session != connectedSession() || lastNetwork != WiFi.isConnected() ||
      strcmp(lastTV, tvState()) || strcmp(lastBLE, ble())) status();
  transfer.poll(playing());
  pollScan();
#ifdef ATOMCAST_BLE
  pollPad();
#endif
  for (int i = 0; i < 512 && uart.available(); ++i)
    uartLines.push(uart.read(), [](char *line) { handle(line, false); });
  for (int i = 0; i < 512 && Serial.available(); ++i)
    usbLines.push(Serial.read(), [](char *line) { handle(line, true); });
}
}  // namespace fc

void setup() { fc::begin(); }
void loop() {
  fc::run();
  delay(1);
}
