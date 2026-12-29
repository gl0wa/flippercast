#ifdef ATOMCAST_BLE
#include "BlePad.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <XboxControllerNotificationParser.h>

#include <atomic>

#include "HidPad.h"

namespace {
const NimBLEUUID hidService(uint16_t(0x1812)), hidReport(uint16_t(0x2a4d));
constexpr uint32_t pairWindow = 30000;
std::atomic<uint32_t> pairUntil{0};
std::atomic<bool> forgetting{false};
enum class State { Idle, Pairing, Connecting, Reconnecting, Playing, Failed };
std::atomic<State> state{State::Idle};

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
Pad latest{};

void store(const Pad &p) {
  portENTER_CRITICAL(&mux);
  latest = p;
  portEXIT_CRITICAL(&mux);
}

class ClientCallbacks : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient *, int) override { store({}); }
} callbacks;

int16_t axis(int raw) {
  constexpr int dead = 4096;
  int delta = raw - 32768;
  if (delta > dead) return (delta - dead) * 1000 / (32767 - dead);
  if (delta < -dead) return (delta + dead) * 1000 / (32768 - dead);
  return 0;
}

void report(NimBLERemoteCharacteristic *, uint8_t *bytes, size_t size, bool) {
  XboxControllerNotificationParser xbox;
  if (size != xbox.expectedDataLen || xbox.update(bytes, size)) return;
  Pad p{};
  p.connected = true;
  p.lx = xbox.btnDirLeft ? -1000 : xbox.btnDirRight ? 1000 : axis(xbox.joyLHori);
  p.ly = xbox.btnDirUp ? -1000 : xbox.btnDirDown ? 1000 : axis(xbox.joyLVert);
  p.rx = axis(xbox.joyRHori);
  p.ry = axis(xbox.joyRVert);
  p.setGamepadButtons(xbox.btnA, xbox.btnB, xbox.btnLS, xbox.btnRS, xbox.btnLB, xbox.btnRB);
  store(p);
}

bool pairingOpen() {
  uint32_t end = pairUntil.load();
  if (!end || forgetting) return false;
  if (int32_t(end - millis()) > 0) return true;
  pairUntil.compare_exchange_strong(end, 0);
  return false;
}

Pad snapshot() {
  portENTER_CRITICAL(&mux);
  Pad p = latest;
  portEXIT_CRITICAL(&mux);
  return p;
}

enum class Profile : uint8_t { Generic, Xbox, Stadia };
const char* profileName(Profile profile) {
  switch (profile) {
    case Profile::Stadia: return "Stadia";
    case Profile::Xbox: return "Xbox";
    default: return "generic HID";
  }
}
struct Peer {
  ble_addr_t address{};
  Profile profile = Profile::Xbox; // The original firmware stored only Xbox peers.
};

NimBLEAddress findPairingPad(Profile& profile, const NimBLEAddress* rejected, size_t count) {
  auto scan = NimBLEDevice::getScan();
  scan->setActiveScan(true);
  scan->setMaxResults(24);
  scan->setInterval(100);
  scan->setWindow(40);
  NimBLEAddress found{};
  const auto results = scan->getResults(1200);
  for (auto device : results) {
    if (!device->isConnectable()) continue;
    const auto address = device->getAddress();
    bool skipped = false;
    for (size_t i = 0; i < count; ++i) skipped |= rejected[i] == address;
    if (skipped) continue;
    const auto name = device->getName();
    const auto appearance = device->getAppearance();
    if (device->getManufacturerData() == std::string("\x06\x00\x03\x00\x80", 5) &&
        appearance == 0x03c4 && device->isAdvertisingService(hidService)) {
      profile = Profile::Xbox;
    } else if (name.compare(0, 6, "Stadia") == 0) {
      // Stadia firmware may advertise the name in the scan response.
      profile = Profile::Stadia;
    } else if (device->isAdvertisingService(hidService) &&
               (appearance == 0x03c3 || appearance == 0x03c4 || appearance == 0x03c0 ||
                !device->haveAppearance())) {
      profile = Profile::Generic;
    } else {
      continue;
    }
    found = address;
    break;
  }
  Serial.printf("BLE scan saw %u devices, candidate=%s\n", unsigned(results.getCount()),
                found.isNull() ? "none" : profileName(profile));
  scan->clearResults();
  return found;
}

bool secure(NimBLEClient &client, NimBLEAddress &address, bool pairing) {
  // Start security once. secureConnection() would retry with fresh pairing
  // automatically on a missing key, which requires a new local hold here.
  if (pairing ? !pairingOpen() : !NimBLEDevice::isBonded(address)) return false;
  if (!NimBLEDevice::startSecurity(client.getConnHandle())) return false;
  uint32_t started = millis();
  while (!forgetting && (!pairing || pairingOpen()) && client.isConnected() && millis() - started < 8000) {
    auto info = client.getConnInfo();
    if (info.isEncrypted() && info.isBonded()) {
      const auto identity = info.getIdAddress();
      if ((!pairing && identity != address) || !NimBLEDevice::isBonded(identity)) return false;
      address = identity;
      return true;
    }
    delay(25);
  }
  return false;
}

Profile identify(NimBLEClient& client, Profile fallback) {
  auto info = client.getService(NimBLEUUID(uint16_t(0x180a)));
  auto pnp = info ? info->getCharacteristic(NimBLEUUID(uint16_t(0x2a50))) : nullptr;
  if (!pnp) return fallback;
  const auto id = pnp->readValue();
  if (id.size() != 7 || id.data()[0] != 2) return fallback; // USB vendor ID source.
  const unsigned vendor = id.data()[1] | (id.data()[2] << 8);
  const unsigned product = id.data()[3] | (id.data()[4] << 8);
  if (vendor == 0x18d1 && product == 0x9400) return Profile::Stadia;
  if (vendor == 0x045e) return Profile::Xbox;
  return fallback;
}

bool subscribeHid(NimBLERemoteService& hid, Profile profile) {
  const auto& characteristics = hid.getCharacteristics(true);
  auto map = hid.getCharacteristic(NimBLEUUID(uint16_t(0x2a4b)));
  if (!map) {
    Serial.println("BLE HID report map missing");
    return false;
  }
  const auto descriptor = map->readValue();
  Serial.printf("BLE HID report map %u bytes\n", unsigned(descriptor.size()));
  for (auto c : characteristics) {
    if (c->getUUID() != hidReport || !c->canNotify()) continue;
    auto reference = c->getDescriptor(NimBLEUUID(uint16_t(0x2908)));
    if (!reference) continue;
    const auto ref = reference->readValue();
    if (ref.size() != 2 || ref.data()[1] != 1) continue;
    HidPad decoder;
    if (!decoder.load(descriptor.data(), descriptor.size(), ref.data()[0], profile != Profile::Generic)) {
      Serial.printf("BLE HID report %u has no supported gamepad layout\n", unsigned(ref.data()[0]));
      continue;
    }
    if (c->subscribe(true, [decoder](NimBLERemoteCharacteristic*, uint8_t* bytes, size_t size, bool) {
          Pad p{};
          if (decoder.decode(bytes, size, p)) store(p);
        }, true)) {
      Serial.printf("BLE HID input subscribed to report %u\n", unsigned(ref.data()[0]));
      return true;
    }
    Serial.printf("BLE HID report %u subscription failed\n", unsigned(ref.data()[0]));
  }
  return false;
}

bool subscribe(NimBLEClient &client, Profile profile, bool pairing) {
  auto hid = client.getService(hidService);
  if (!hid) {
    Serial.println("BLE HID service missing");
    return false;
  }
  bool subscribed = subscribeHid(*hid, profile);
  if (!subscribed && profile == Profile::Xbox) {
    for (auto c : hid->getCharacteristics(true)) {
      if (c->getUUID() != hidReport || !c->canNotify()) continue;
      if (c->canRead()) c->readValue();
      if (c->subscribe(true, report, true)) subscribed = true;
    }
  }
  if (!subscribed) return false;
  uint32_t started = millis();
  while (!forgetting && (!pairing || pairingOpen()) && client.isConnected() && millis() - started < 10000) {
    if (snapshot().connected) return true;
    delay(25);
  }
  Serial.println("BLE no usable input report received");
  return false;
}

// All blocking radio operations run off the game/Cast loop. Keep only the
// validated peer's address here. NimBLE owns the bond and its keys in NVS.
void worker(void *) {
  Preferences saved;
  auto client = NimBLEDevice::createClient();
  if (!client || !saved.begin("fc-ble")) {
    state = State::Failed;
    vTaskDelete(nullptr);
    return;
  }
  client->setClientCallbacks(&callbacks, false);
  client->setConnectRetries(0);
  client->setConnectTimeout(2000);
  client->setConnectionParams(8, 16, 0, 150, 160, 48);
  Peer peer;
  if (saved.getBytesLength("pad") == sizeof peer) {
    saved.getBytes("pad", &peer, sizeof peer);
  } else if (saved.getBytesLength("peer") == sizeof peer.address) {
    saved.getBytes("peer", &peer.address, sizeof peer.address);
  }
  NimBLEAddress known(peer.address);
  NimBLEAddress rejected[8];
  size_t rejectedCount = 0;
  uint32_t rejectedWindow = 0;
  for (;;) {
    if (forgetting) {
      // Only remove this bridge's peer. Do not clear unrelated NimBLE bonds.
      if ((!known.isNull() && NimBLEDevice::isBonded(known) && !NimBLEDevice::deleteBond(known)) ||
          !saved.clear()) {
        state = State::Failed;
        delay(1000);
        continue;
      }
      peer = {};
      known = NimBLEAddress{};
      forgetting = false;
    }
    const bool pairing = pairingOpen();
    const auto window = pairUntil.load();
    if (window != rejectedWindow) {
      rejectedWindow = window;
      rejectedCount = 0;
    }
    NimBLEAddress address = known;
    Profile profile = peer.profile;
    if (pairing) {
      state = State::Pairing;
      address = findPairingPad(profile, rejected, rejectedCount);
      if (address.isNull() || !pairingOpen()) {
        delay(50);
        continue;
      }
      if (NimBLEDevice::isBonded(address) && !NimBLEDevice::deleteBond(address)) continue;
      state = State::Connecting;
    } else if (known.isNull() || !NimBLEDevice::isBonded(known)) {
      state = State::Idle;
      delay(100);
      continue;
    } else {
      state = State::Reconnecting;
    }

    // Bond only inside the local window. Reconnect still requires encryption
    // using the saved bond.
    NimBLEDevice::setSecurityAuth(pairing, false, true);
    const auto advertised = address;
    if (pairing) Serial.printf("BLE connecting to %s\n", profileName(profile));
    const bool connected = client->connect(address);
    const bool encrypted = connected && secure(*client, address, pairing);
    if (pairing && !connected) Serial.println("BLE connection failed");
    if (pairing && connected && !encrypted) Serial.println("BLE pairing or encryption failed");
    if (encrypted && pairing && profile != Profile::Xbox) profile = identify(*client, profile);
    bool ready = encrypted && subscribe(*client, profile, pairing) && !forgetting;
    if (ready && pairing) {
      uint32_t expected = window;
      ready = pairingOpen() && pairUntil.compare_exchange_strong(expected, 0);
    }
    if (ready) {
      if (pairing) {
        Peer next;
        next.address = *address.getBase();
        next.profile = profile;
        if (saved.putBytes("pad", &next, sizeof next) == sizeof next) {
          if (!known.isNull() && known != address) NimBLEDevice::deleteBond(known);
          peer = next;
          known = address;
        } else {
          ready = false;
        }
      }
    }
    if (ready) {
      state = State::Playing;
      Serial.println("BLE gamepad connected");
      while (client->isConnected() && !forgetting) delay(50);
      Serial.println("BLE gamepad disconnected");
    }
    if (client->isConnected()) client->disconnect();
    if (pairing && !ready) {
      if (address != known && NimBLEDevice::isBonded(address)) NimBLEDevice::deleteBond(address);
      if (rejectedCount < sizeof rejected / sizeof rejected[0]) rejected[rejectedCount++] = advertised;
    }
    store({});
    state = pairingOpen() ? State::Pairing : State::Reconnecting;
    for (int i = 0; i < 40 && !forgetting && !pairingOpen(); ++i) delay(100);
  }
}
}  // namespace

void blePadBegin() {
  if (!NimBLEDevice::init("FlipperCast")) {
    state = State::Failed;
    return;
  }
  if (xTaskCreate(worker, "ble-pad", 6144, nullptr, 1, nullptr) != pdPASS) state = State::Failed;
}

bool blePadPair() {
  if (forgetting) return false;
  if (state == State::Idle || state == State::Reconnecting) {
    pairUntil = millis() + pairWindow;
    Serial.println("BLE pairing window open");
    return true;
  }
  return pairingOpen();
}

void blePadCancel() { pairUntil = 0; }

void blePadForget() {
  forgetting = true;
  blePadCancel();
}

Pad blePadRead() { return !forgetting && state == State::Playing ? snapshot() : Pad{}; }

const char *blePadStatus() {
  if (state == State::Failed) return "failed";
  if (forgetting) return "forgetting";
  if (state == State::Playing) return "connected";
  if (pairingOpen()) return state == State::Connecting ? "connecting" : "pairing";
  if (state == State::Reconnecting) return "reconnecting";
  return "idle";
}
#endif
