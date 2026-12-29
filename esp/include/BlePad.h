#pragma once

#include "Pad.h"

void blePadBegin();
bool blePadPair();
void blePadCancel();
void blePadForget();
Pad blePadRead();
const char *blePadStatus();
