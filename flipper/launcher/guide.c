#include "guide.h"
#include <stdio.h>
#include <string.h>

TvAction tv_action(bool online, bool wifi, bool playing, const char* mode) {
    if(!online) return CheckBoard;
    if(!wifi) return CheckWifi;
    if(playing) return OpenRemote;
    return !strcmp(mode, "local") ? FindLocal : FindCast;
}

const char* tv_guide(TvAction action, char rows[4][RowWidth]) {
    static const char* const tips[][4] = {
        [CheckBoard] = {"Check ESP board", "Check board power", "and GPIO pins", "OK to check again"},
        [CheckWifi] = {"Wi-Fi offline", "Check Wi-Fi setup", "on the ESP board", "OK to check again"},
        [FindLocal] = {"Pair a local TV", "Open FlipperCast", "on TV. Show code.", "OK to find TVs"},
        [FindCast] = {"Connect to Cast", "Turn on your TV.", "Use the same Wi-Fi.", "OK to find TVs"},
        [OpenRemote] = {"TV connected", "Use arrows and OK", "to control your TV.", "OK for TV remote"},
    };
    for(int i = 0; i < 3; i++)
        snprintf(rows[i], RowWidth, "%s", tips[action][i + 1]);
    snprintf(rows[3], RowWidth, "Back for menu");
    return tips[action][0];
}

void tv_digits(char row[RowWidth], const char code[7], unsigned cursor) {
    for(unsigned i = 0; i < 6; i++)
        snprintf(&row[i * 3], 4, i == cursor ? "[%c]" : " %c ", code[i]);
}
