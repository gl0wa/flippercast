#include "wire.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

bool fc_receive(FcReceiver* rx, uint8_t b) {
    if(b != '\n') {
        if(!b || rx->used >= FC_FRAME - 1) rx->discard = true;
        if(!rx->discard) rx->line[rx->used++] = (char)b;
        return false;
    }
    size_t len = rx->used;
    rx->used = 0;
    if(len && rx->line[len - 1] == '\r') --len;
    rx->line[len] = 0;
    FcJson* doc = &rx->event;
    int64_t version;
    bool valid = !rx->discard && len <= 511 && fc_parse(doc, rx->line, len) &&
                 fc_number(fc_get(doc, doc->nodes + 1, "v"), &version) && version == 1 &&
                 *fc_str(fc_get(doc, doc->nodes + 1, "type"));
    rx->discard = false;
    if(!valid) ++rx->dropped;
    return valid;
}

static bool send_line(FcClient* c, char* frame, int n) {
    return n > 0 && n <= 512 && fc_write(c, frame, n);
}

#define FRAME(...)                                                                                 \
    do {                                                                                           \
        char frame[FC_FRAME];                                                                      \
        int length = snprintf(frame, sizeof frame, __VA_ARGS__);                                   \
        return send_line(c, frame, length);                                                        \
    } while(0)

bool fc_command(FcClient* c, FcCommand command) {
    static const char* const names[] = {"status", "discover", "scan",  "pair",  "cancel",
                                        "forget", "stop",     "abort", "tracks"};
    if((unsigned)command >= sizeof names / sizeof *names) return false;
    if(command == FcTracks)
        FRAME("{\"v\":1,\"type\":\"tracks\",\"tracks\":[{\"id\":\"selected\",\"title\":\"Selected "
              "MP3\"}]}\n");
    FRAME("{\"v\":1,\"type\":\"%s\"}\n", names[command]);
}

bool fc_input(FcClient* c, FcKey key) {
    static const char* const keys[] = {"up",   "down",  "left",      "right", "ok",      "back",
                                       "play", "pause", "playpause", "next",  "previous"};
    if((unsigned)key >= sizeof keys / sizeof *keys) return false;
    FRAME("{\"v\":1,\"type\":\"input\",\"key\":\"%s\"}\n", keys[key]);
}

bool fc_launch(FcClient* c, int index, bool confirm) {
    if(index < -1 || index > 255) return false;
    const char* flag = confirm ? ",\"confirm\":true" : "";
    if(index < 0) FRAME("{\"v\":1,\"type\":\"launch\"%s}\n", flag);
    FRAME("{\"v\":1,\"type\":\"launch\",\"index\":%d%s}\n", index, flag);
}

bool fc_change_mode(FcClient* c, bool local) {
    FRAME("{\"v\":1,\"type\":\"mode\",\"mode\":\"%s\",\"confirm\":true}\n", local ? "local" : "hybrid");
}

bool fc_local(FcClient* c, const char* code) {
    return fc_local_at(c, code, NULL);
}

bool fc_local_at(FcClient* c, const char* code, const char* host) {
    if(!code || strlen(code) != 6 || strspn(code, "0123456789") != 6) return false;
    if(host) {
        size_t n = strlen(host);
        if(n < 7 || n > 15 || strspn(host, "0123456789.") != n) return false;
        FRAME("{\"v\":1,\"type\":\"local\",\"code\":\"%s\",\"host\":\"%s\"}\n", code, host);
    }
    FRAME("{\"v\":1,\"type\":\"local\",\"code\":\"%s\"}\n", code);
}

static bool digest(const char* hash) {
    return strlen(hash) == 64 && strspn(hash, "0123456789abcdef") == 64;
}

bool fc_begin(FcClient* c, uint32_t size, const char* hash) {
    if(!size) return false;
    if(!hash) FRAME("{\"v\":1,\"type\":\"begin\",\"kind\":\"mp3\",\"size\":%" PRIu32 "}\n", size);
    if(!digest(hash) || size > 16384) return false;
    FRAME("{\"v\":1,\"type\":\"begin\",\"kind\":\"package\",\"size\":%" PRIu32
          ",\"sha256\":\"%s\"}\n",
          size, hash);
}

bool fc_audio_begin(FcClient* c, uint32_t size) {
    if(!size || size > 256UL * 1024 * 1024) return false;
    FRAME("{\"v\":1,\"type\":\"begin\",\"kind\":\"mp3\",\"size\":%" PRIu32 ",\"seek\":true}\n", size);
}

static bool chunk(FcClient* c, uint32_t offset, const uint8_t* bytes, size_t count,
                  const char* hash) {
    if(!count || count > FC_CHUNK || !bytes) return false;
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char encoded[4 * (FC_CHUNK / 3) + 1];
    size_t at = 0;
    for(size_t i = 0; i < count; i += 3) {
        uint32_t x = bytes[i] << 16;
        if(i + 1 < count) x |= bytes[i + 1] << 8;
        if(i + 2 < count) x |= bytes[i + 2];
        encoded[at++] = alphabet[x >> 18];
        encoded[at++] = alphabet[(x >> 12) & 63];
        encoded[at++] = i + 1 < count ? alphabet[(x >> 6) & 63] : '=';
        encoded[at++] = i + 2 < count ? alphabet[x & 63] : '=';
    }
    encoded[at] = 0;
    if(hash)
        FRAME("{\"v\":1,\"type\":\"chunk\",\"offset\":%" PRIu32
              ",\"data\":\"%s\",\"sha256\":\"%s\"}\n", offset, encoded, hash);
    FRAME("{\"v\":1,\"type\":\"chunk\",\"offset\":%" PRIu32 ",\"data\":\"%s\"}\n", offset, encoded);
}

bool fc_chunk(FcClient* c, uint32_t offset, const uint8_t* bytes, size_t count) {
    return chunk(c, offset, bytes, count, NULL);
}

bool fc_audio_chunk(FcClient* c, uint32_t offset, const uint8_t* bytes, size_t count,
                    const char* hash) {
    return count <= FC_AUDIO_CHUNK && hash && digest(hash) && chunk(c, offset, bytes, count, hash);
}

bool fc_end(FcClient* c, const char* hash) {
    if(!hash) FRAME("{\"v\":1,\"type\":\"end\"}\n");
    if(!digest(hash)) return false;
    FRAME("{\"v\":1,\"type\":\"end\",\"sha256\":\"%s\"}\n", hash);
}

bool fc_sample(FcClient* c, int rssi) {
    if(rssi < -140 || rssi > 0) return false;
    FRAME("{\"v\":1,\"type\":\"signal\",\"band\":\"subghz\",\"frequency\":433920000,\"rssi\":%d}\n",
          rssi);
}

bool fc_sd_get(FcClient* c, const char* hash, uint32_t offset) {
    if(!hash || !digest(hash) || offset >= 16384) return false;
    FRAME("{\"v\":1,\"type\":\"sd_get\",\"sha256\":\"%s\",\"offset\":%" PRIu32 "}\n", hash, offset);
}

bool fc_sd_result(FcClient* c, const char* hash, FcSdResult result) {
    static const char* const names[] = {"installed", "rejected", "failed"};
    if(!hash || !digest(hash) || (unsigned)result >= sizeof names / sizeof *names) return false;
    FRAME("{\"v\":1,\"type\":\"sd_result\",\"sha256\":\"%s\",\"status\":\"%s\"}\n", hash,
          names[result]);
}

bool fc_reply(FcClient* client, char frame[FC_FRAME]) {
    size_t n = strlen(frame);
    if(!n || n > 500 || strchr(frame, '\r') || strchr(frame, '\n')) return false;
    frame[n++] = '\n';
    frame[n] = 0;
    return fc_write(client, frame, n);
}
