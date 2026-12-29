#pragma once
#include "../client/json.h"
typedef enum { None, PairPad, ForgetPad, CancelPair, Sample, Music, ChooseApp } FcRequest;
FcRequest fc_request(const FcJson* doc);
