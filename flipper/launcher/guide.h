#pragma once
#include <stdbool.h>

enum { RowWidth = 32 };
typedef enum { CheckBoard, CheckWifi, FindLocal, FindCast, OpenRemote } TvAction;

TvAction tv_action(bool online, bool wifi, bool playing, const char* mode);
const char* tv_guide(TvAction action, char rows[4][RowWidth]);
void tv_digits(char row[RowWidth], const char code[7], unsigned cursor);
