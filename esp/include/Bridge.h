#pragma once
#include <Arduino.h>
#include "Protocol.h"

namespace fc {
extern const Settings &settings;
bool verifyTV(const char *id, const uint8_t *leaf, const uint8_t *key);
extern bool configured;
void output(const char *line);
void event(const JsonDocument &doc, bool forward = false);
void error(const char *code);
void feedback(const uint8_t *bytes, size_t length);
void status();
bool send(const char *line);
bool playing();
uint32_t connectedSession();
void beginTV();
void commandTV(JsonObjectConst doc);
void pollTV();
const char *tvState();
IPAddress target();
}  // namespace fc
