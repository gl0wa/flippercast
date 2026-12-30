#ifdef ATOMCAST_BLE
#include "BlePad.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <XboxControllerNotificationParser.h>

#include "BlePadSession.h"
#include "HidPad.h"

namespace {
const NimBLEUUID hidService(uint16_t(0x1812)), hidReport(uint16_t(0x2a4d));
BlePadSession session;

class ClientCallbacks : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient *, int) override { session.disconnect(); }
} callbacks;

int16_t axis(int raw) {
  constexpr int dead = 4096;
  int delta = raw - 32768;
  if (delta > dead) return (delta - dead) * 1000 / (32767 - dead);
  if (delta < -dead) return (delta + dead) * 1000 / (32768 - dead);
  return 0;
}

void xboxReport(uint32_t id, uint8_t *bytes, size_t size) {
  XboxControllerNotificationParser xbox;
  if (size != xbox.expectedDataLen || xbox.update(bytes, size)) return;
  Pad p{};
  p.connected = true;
  p.lx = xbox.btnDirLeft ? -1000 : xbox.btnDirRight ? 1000 : axis(xbox.joyLHori);
  p.ly = xbox.btnDirUp ? -1000 : xbox.btnDirDown ? 1000 : axis(xbox.joyLVert);
  p.rx = axis(xbox.joyRHori);
  p.ry = axis(xbox.joyRVert);
  p.setGamepadButtons(xbox.btnA, xbox.btnB, xbox.btnLS, xbox.btnRS, xbox.btnLB, xbox.btnRB);
  session.report(id, p);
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

bool secure(NimBLEClient &client, NimBLEAddress &address, bool pairing, uint32_t id) {
  // Start security once. secureConnection() would retry with fresh pairing
  // automatically on a missing key. Require local Forget and Pair instead.
  if (!session.active(id, millis()) || (!pairing && !NimBLEDevice::isBonded(address))) return false;
  if (!NimBLEDevice::startSecurity(client.getConnHandle())) return false;
  uint32_t started = millis();
  while (session.active(id, millis()) && client.isConnected() && millis() - started < 8000) {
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

bool subscribeHid(NimBLERemoteService& hid, Profile profile, uint32_t id) {
  const auto& characteristics = hid.getCharacteristics(true);
  auto map = hid.getCharacteristic(NimBLEUUID(uint16_t(0x2a4b)));
  if (!map) {
    Serial.println("BLE HID report map missing");
    return false;
  }
  const auto descriptor = map->readValue();
  Serial.printf("BLE HID report map %u bytes\n", unsigned(descriptor.size()));
  for (auto c : characteristics) {
    if (!session.active(id, millis())) return false;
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
    if (c->subscribe(true, [decoder, id](NimBLERemoteCharacteristic*, uint8_t* bytes, size_t size, bool) {
          Pad p{};
          if (decoder.decode(bytes, size, p)) session.report(id, p);
        }, true)) {
      Serial.printf("BLE HID input subscribed to report %u\n", unsigned(ref.data()[0]));
      return true;
    }
    Serial.printf("BLE HID report %u subscription failed\n", unsigned(ref.data()[0]));
  }
  return false;
}

bool subscribe(NimBLEClient &client, Profile profile, uint32_t id) {
  auto hid = client.getService(hidService);
  if (!hid) {
    Serial.println("BLE HID service missing");
    return false;
  }
  bool subscribed = subscribeHid(*hid, profile, id);
  if (!subscribed && profile == Profile::Xbox) {
    for (auto c : hid->getCharacteristics(true)) {
      if (!session.active(id, millis())) return false;
      if (c->getUUID() != hidReport || !c->canNotify()) continue;
      if (c->canRead()) c->readValue();
      if (c->subscribe(true, [id](NimBLERemoteCharacteristic*, uint8_t* bytes, size_t size, bool) {
            xboxReport(id, bytes, size);
          }, true)) subscribed = true;
    }
  }
  if (!subscribed) return false;
  uint32_t started = millis();
  while (session.active(id, millis()) && client.isConnected() && millis() - started < 10000) {
    if (session.validate(id, millis())) return true;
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
    session.fail();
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
    if (session.needsForget()) {
      // Only remove this bridge's peer. Do not clear unrelated NimBLE bonds.
      if ((!known.isNull() && NimBLEDevice::isBonded(known) && !NimBLEDevice::deleteBond(known)) ||
          !saved.clear()) {
        session.fail();
        delay(1000);
        continue;
      }
      peer = {};
      known = NimBLEAddress{};
      session.forgotten();
    }
    // NimBLE disconnect is asynchronous. Let the old callback finish
    // before assigning a new attempt to this client.
    if (client->getConnHandle() != BLE_HS_CONN_HANDLE_NONE) {
      if (client->isConnected()) client->disconnect();
      delay(100);
      continue;
    }
    const bool bonded = !known.isNull() && NimBLEDevice::isBonded(known);
    session.setSaved(bonded);
    const auto window = session.window(millis());
    const bool pairing = window != 0;
    if (window != rejectedWindow) {
      rejectedWindow = window;
      rejectedCount = 0;
    }
    NimBLEAddress address = known;
    Profile profile = peer.profile;
    if (pairing) {
      address = findPairingPad(profile, rejected, rejectedCount);
      if (address.isNull()) {
        delay(50);
        continue;
      }
    } else if (!bonded) {
      delay(100);
      continue;
    }

    const auto id = session.begin(window, millis());
    if (!id) continue;
    const auto advertised = address;
    // Do not erase an existing bond just because its advertisement was
    // seen in a scan. Forget explicitly before repairing a lost key.
    const bool existing = pairing && NimBLEDevice::isBonded(address);
    const bool newBond = pairing && !existing;
    NimBLEDevice::setSecurityAuth(newBond, false, true);
    if (pairing) Serial.printf("BLE connecting to %s\n", profileName(profile));
    const bool connected = (!existing || address == known) && session.active(id, millis()) &&
                           client->connect(address);
    const bool encrypted = connected && secure(*client, address, newBond, id);
    if (pairing && !connected) Serial.println("BLE connection failed");
    if (pairing && connected && !encrypted) Serial.println("BLE pairing or encryption failed");
    if (encrypted && pairing && profile != Profile::Xbox && session.active(id, millis()))
      profile = identify(*client, profile);
    bool ready = encrypted && session.active(id, millis()) && subscribe(*client, profile, id);
    if (ready && pairing) {
      Peer next;
      next.address = *address.getBase();
      next.profile = profile;
      if (saved.putBytes("pad", &next, sizeof next) == sizeof next) {
        if (!known.isNull() && known != address) NimBLEDevice::deleteBond(known);
        peer = next;
        known = address;
        session.setSaved(true);
      } else {
        ready = false;
      }
    }
    if (ready && session.play(id)) {
      Serial.println("BLE gamepad connected");
      while (client->isConnected() && session.active(id, millis())) delay(50);
      Serial.println("BLE gamepad disconnected");
    }
    session.disconnect();
    if (client->isConnected()) client->disconnect();
    if (pairing && !ready) {
      if (newBond && (!bonded || address != known) && NimBLEDevice::isBonded(address))
        NimBLEDevice::deleteBond(address);
      if (rejectedCount < sizeof rejected / sizeof rejected[0]) rejected[rejectedCount++] = advertised;
    }
    for (int i = 0; i < 40 && !session.needsForget() && !session.window(millis()); ++i) delay(100);
  }
}
}  // namespace

void blePadBegin() {
  if (!NimBLEDevice::init("FlipperCast")) {
    session.fail();
    return;
  }
  if (xTaskCreate(worker, "ble-pad", 6144, nullptr, 1, nullptr) != pdPASS) session.fail();
}

bool blePadPair() { return session.pair(millis()); }
void blePadCancel() { session.cancel(); }
void blePadForget() { session.forget(); }
Pad blePadRead() { return session.read(); }
const char *blePadStatus() { return session.status(millis()); }
#endif
