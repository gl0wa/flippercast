#include "guide.h"
#include <stdio.h>
#include <string.h>

TvAction tv_action(bool online, bool wifi, bool playing, const char* mode) {
    if(!online) return CheckBoard;
    bool legacy = !strcmp(mode, "local");
    if(!legacy && strcmp(mode, "hybrid")) return SetupUsb;
    if(!wifi) return CheckWifi;
    if(legacy) return playing ? StopOld : RestoreCast;
    return playing ? OpenRemote : FindCast;
}

const char* tv_guide(TvAction action, char rows[4][RowWidth]) {
    static const char* const tips[][4] = {
        [CheckBoard] = {"Check ESP board", "Check board power", "and GPIO pins", "OK to check again"},
        [SetupUsb] = {"Cast setup", "Connect ESP by USB", "Run Cast setup on PC", "OK to check again"},
        [CheckWifi] = {"Wi-Fi offline", "Check ESP Wi-Fi", "settings via USB", "OK to check again"},
        [StopOld] = {"Bridge busy", "End the old session", "before using Cast.", "OK to review stop"},
        [RestoreCast] = {"Restore Cast", "Try saved settings.", "Bridge will restart.", "OK to review"},
        [FindCast] = {"Connect to Cast", "Turn on your TV.", "Use the same Wi-Fi.", "OK to find TVs"},
        [OpenRemote] = {"TV connected", "Use arrows and OK", "to control your TV.", "OK for TV remote"},
    };
    for(int i = 0; i < 3; i++)
        snprintf(rows[i], RowWidth, "%s", tips[action][i + 1]);
    snprintf(rows[3], RowWidth, "Back for menu");
    return tips[action][0];
}
