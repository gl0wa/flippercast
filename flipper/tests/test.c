#include "../client/wire.h"
#include "../launcher/package.h"
#include "../launcher/request.h"
#include "../launcher/guide.h"
#include "../launcher/inbox.h"
#include "../example/demo.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void test_store(void);
static char sent[FC_FRAME];
bool fc_write(FcClient* client, const char* line, size_t size) {
    (void)client;
    assert(size <= 512 && line[size - 1] == '\n');
    memcpy(sent, line, size);
    sent[size] = 0;
    return true;
}

static bool feed(FcReceiver* rx, const char* bytes) {
    bool got = false;
    while(*bytes)
        got |= fc_receive(rx, *bytes++);
    return got;
}

static bool announce(FcInbox* in, const char* hash, unsigned size, uint32_t now) {
    FcReceiver rx = {0};
    char line[FC_FRAME];
    snprintf(line, sizeof line, "{\"v\":1,\"type\":\"sd_offer\",\"size\":%u,\"sha256\":\"%s\"}\n",
             size, hash);
    assert(feed(&rx, line));
    return fc_offer(in, &rx.event, now);
}

static bool deliver(FcInbox* in, unsigned offset, const char* encoded) {
    FcReceiver rx = {0};
    char line[FC_FRAME];
    snprintf(line, sizeof line, "{\"v\":1,\"type\":\"sd_data\",\"offset\":%u,\"data\":\"%s\"}\n",
             offset, encoded);
    assert(feed(&rx, line));
    return fc_data(in, NULL, &rx.event, 123);
}

static void phone(void) {
    FcInbox in = {0};
    FcPackage pkg = {0};
    uint8_t input[FC_PACKAGE_MAX], bytes[FC_PACKAGE_MAX];
    char scratch[FC_PACKAGE_MAX + 1], sha[65], expected[FC_FRAME];
    SHA256_CTX ctx;
    memset(input, ' ', sizeof input);
    memcpy(input, demo, sizeof demo - 1);
    sha256_init(&ctx);
    sha256_update(&ctx, input, sizeof input);
    fc_hash_finish(&ctx, sha);
    sent[0] = 0;
    assert(!announce(&in, sha, 0, 10));
    assert(!announce(&in, sha, sizeof input + 1, 10));
    assert(!announce(&in, "BAD", 20, 10));
    assert(announce(&in, sha, sizeof input, 10));
    assert(!announce(&in, sha, sizeof input, 11) && in.offered == 10);
    assert(!in.bytes && !sent[0]);
    assert(!deliver(&in, 0, "e30=")); // unsolicited bytes
    assert(!fc_download(&in, NULL, bytes, sizeof bytes - 1, 12) && !sent[0]);
    assert(fc_download(&in, NULL, bytes, sizeof bytes, 12));
    assert(!announce(&in, sha, 123, 13) && in.size == sizeof input);
    assert(!fc_verify_offer(&in, &pkg, scratch, sizeof scratch));
    assert(!deliver(&in, 240, "e30=") && !in.offset);
    assert(!deliver(&in, 0, "a===") && !in.offset);
    assert(!deliver(&in, 0, "aQ=A") && !in.offset);
    assert(!deliver(&in, 0, "aR==") && !in.offset);
    assert(!deliver(&in, 0, "aaaaa") && !in.offset);
    char oversized[325];
    memset(oversized, 'A', 324);
    oversized[324] = 0;
    assert(!deliver(&in, 0, oversized) && !in.offset);
    for(size_t offset = 0; offset < sizeof input; offset += 240) {
        snprintf(expected, sizeof expected,
                 "{\"v\":1,\"type\":\"sd_get\",\"sha256\":\"%s\",\"offset\":%u}\n", sha,
                 (unsigned)offset);
        assert(!strcmp(sent, expected));
        size_t n = sizeof input - offset;
        if(n > 240) n = 240;
        // Reuse the production encoder to build the opposite direction frame.
        assert(fc_chunk(NULL, offset, input + offset, n));
        char* start = strstr(sent, "\"data\":\"") + 8;
        *strchr(start, '"') = 0;
        assert(deliver(&in, offset, start));
        assert(in.offset == offset + n && !memcmp(input, bytes, in.offset));
        assert(!deliver(&in, offset, "e30=")); // replay
    }
    assert(!deliver(&in, sizeof input, "aQ=="));
    assert(!fc_verify_offer(&in, &pkg, scratch, sizeof scratch - 1));
    assert(fc_verify_offer(&in, &pkg, scratch, sizeof scratch));
    assert(!memcmp(input, bytes, sizeof bytes) && !strcmp(pkg.sha, sha));
    bytes[sizeof bytes - 1] = '\n';
    assert(!fc_verify_offer(&in, &pkg, scratch, sizeof scratch));
    assert(fc_sd_result(NULL, sha, FcInstalledResult) && strstr(sent, "\"status\":\"installed\""));
    assert(fc_sd_result(NULL, sha, FcRejectedResult) && strstr(sent, "\"status\":\"rejected\""));
    assert(fc_sd_result(NULL, sha, FcFailedResult) && strstr(sent, "\"status\":\"failed\""));
    assert(!fc_sd_result(NULL, sha, (FcSdResult)6));
    assert(!fc_sd_get(NULL, "bad", 0) && !fc_sd_get(NULL, sha, 16384));
    in = (FcInbox){0};
    assert(announce(&in, sha, 1, 1) && fc_download(&in, NULL, bytes, sizeof bytes, 2));
    assert(!deliver(&in, 0, "e30=")); // exceeds advertised size
    assert(deliver(&in, 0, "eA==") && in.offset == 1);
    sha256_init(&ctx);
    sha256_update(&ctx, bytes, 1);
    fc_hash_finish(&ctx, in.sha);
    assert(!fc_verify_offer(&in, &pkg, scratch, sizeof scratch)); // matching hash, invalid package
    puts("phone offer, bounded download and verification tests passed");
}

static size_t read_file(const char* path, char* buf) {
    FILE* f = fopen(path, "rb");
    assert(f);
    size_t n = fread(buf, 1, FC_PACKAGE_MAX + 1, f);
    fclose(f);
    assert(n <= FC_PACKAGE_MAX);
    buf[n] = 0;
    return n;
}

static int validate(const char* path, const char* release) {
    char buf[FC_PACKAGE_MAX + 1], meta[FC_PACKAGE_MAX + 1];
    size_t n = read_file(path, buf);
    FcJson doc, r;
    FcPackage pkg = {0};
    SHA256_CTX ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, (uint8_t*)buf, n);
    fc_hash_finish(&ctx, pkg.sha);
    if(!fc_parse(&doc, buf, n) || !fc_package(&doc, &pkg)) return 1;
    if(release) {
        size_t m = read_file(release, meta);
        if(!fc_parse(&r, meta, m) || !fc_release(&r, &doc, pkg.sha, n)) return 1;
    }
    return 0;
}

static bool read_bytes(void* file, uint8_t* data, size_t n) {
    if(!file) return false;
    memcpy(data, file, n);
    return true;
}

static bool seek_fail(void* file, uint32_t offset) {
    (void)file;
    assert(offset == 1);
    return false;
}

static void audio_requests(void) {
    FcTransfer t;
    FcReceiver rx = {0};
    assert(!fc_start_audio(&t, NULL, 0, 0));
    assert(!fc_start_audio(&t, NULL, 0, 268435457));
    assert(fc_start_audio(&t, NULL, 0, 3));
    assert(strstr(sent, "\"seek\":true"));
    const char* invalid[] = {
        "\"offset\":-1,\"count\":1", "\"offset\":3,\"count\":1", "\"offset\":2,\"count\":2",
        "\"offset\":0,\"count\":0", "\"offset\":0,\"count\":277", "\"offset\":\"1\",\"count\":1",
        "\"offset\":1,\"count\":1,\"path\":\"/ext/other\"", "\"count\":1"};
    for(size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) {
        char line[128];
        snprintf(line, sizeof line, "{\"v\":1,\"type\":\"audio_get\",%s}\n", invalid[i]);
        assert(feed(&rx, line));
        assert(!fc_audio_get(&t, NULL, 1, &rx.event, NULL, NULL, NULL));
    }
    assert(feed(&rx, "{\"v\":1,\"type\":\"audio_get\",\"offset\":1,\"count\":1}\n"));
    assert(!fc_audio_get(&t, NULL, 1, &rx.event, seek_fail, NULL, NULL));
    assert(feed(&rx, "{\"v\":1,\"type\":\"audio_get\",\"offset\":0,\"count\":3}\n"));
    assert(!fc_audio_get(&t, NULL, 1, &rx.event, NULL, read_bytes, NULL));
    assert(fc_audio_get(&t, NULL, 2, &rx.event, NULL, read_bytes, "abc"));
    assert(t.sent == 3 && !fc_complete(&t));
    assert(!fc_ack(&t, NULL, 3, 3, read_bytes, "abc"));

    // A legacy bridge ACKs the begin immediately. Stay sequential from then on.
    assert(fc_start_audio(&t, NULL, 0, 3));
    assert(fc_ack(&t, NULL, 1, 0, read_bytes, "abc"));
    assert(!fc_audio_get(&t, NULL, 2, &rx.event, NULL, NULL, NULL));
    assert(fc_ack(&t, NULL, 3, 3, read_bytes, "abc") && fc_complete(&t));
}

static void transfers(void) {
    FcTransfer t;
    uint8_t bytes[FC_CHUNK] = {0};
    const char* sha = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    assert(!fc_start(&t, NULL, 0, 16385, sha));
    assert(fc_start(&t, NULL, 0, 3, sha));
    FcReceiver rx = {0};
    assert(feed(&rx, "{\"v\":1,\"type\":\"audio_get\",\"offset\":0,\"count\":3}\n"));
    assert(!fc_audio_get(&t, NULL, 1, &rx.event, NULL, NULL, NULL));
    assert(!fc_ack(&t, NULL, 1, 1, read_bytes, "abc"));
    assert(!fc_ack(&t, NULL, 2, 0, read_bytes, NULL));
    assert(fc_ack(&t, NULL, 3, 0, read_bytes, "abc"));
    assert(!fc_complete(&t));
    assert(!fc_ack(&t, NULL, 4, 0, read_bytes, "abc"));
    assert(fc_ack(&t, NULL, 5, 3, read_bytes, "abc"));
    assert(fc_complete(&t) && strstr(sent, "\"end\""));
    assert(!fc_ack(&t, NULL, 6, 3, read_bytes, "abc"));
    assert(fc_start(&t, NULL, 7, 3, sha));
    assert(fc_ack(&t, NULL, 8, 0, read_bytes, "abd"));
    assert(!fc_ack(&t, NULL, 9, 3, read_bytes, "abd"));
    assert(!fc_complete(&t));
    assert(fc_start(&t, NULL, 10, 3, NULL));
    assert(fc_ack(&t, NULL, 11, 0, read_bytes, "abc"));
    assert(fc_ack(&t, NULL, 12, 3, read_bytes, "abc"));
    assert(strstr(sent, sha));
    assert(fc_start(&t, NULL, 13, FC_CHUNK + 1, NULL));
    assert(fc_ack(&t, NULL, 14, 0, read_bytes, bytes));
    assert(t.sent == FC_CHUNK);
    assert(fc_ack(&t, NULL, 15, FC_CHUNK, read_bytes, bytes));
    assert(t.sent == FC_CHUNK + 1);
    assert(fc_ack(&t, NULL, 16, t.sent, read_bytes, bytes));
    assert(fc_complete(&t));
}

static void guide(void) {
    // A stale active session must never route buttons to the TV.
    assert(tv_action(false, true, true, "local") == CheckBoard);
    assert(tv_action(true, false, true, "local") == CheckWifi);
    assert(tv_action(true, true, false, "local") == FindLocal);
    assert(tv_action(true, true, false, "hybrid") == FindCast);
    assert(tv_action(true, true, true, "local") == OpenRemote);
    char rows[4][RowWidth];
    for(TvAction action = CheckBoard; action <= OpenRemote; action++) {
        const char* title = tv_guide(action, rows);
        assert(*title && strlen(title) <= 16);
        for(unsigned i = 0; i < 4; i++)
            assert(*rows[i] && strlen(rows[i]) <= 20);
        assert(strstr(rows[2], "OK") && strstr(rows[3], "Back"));
    }
    for(unsigned cursor = 0; cursor < 6; cursor++) {
        tv_digits(rows[0], "012345", cursor);
        assert(strlen(rows[0]) == 18);
        for(unsigned i = 0; i < 6; i++) {
            assert(rows[0][i * 3] == (i == cursor ? '[' : ' '));
            assert(rows[0][i * 3 + 1] == '0' + (int)i);
            assert(rows[0][i * 3 + 2] == (i == cursor ? ']' : ' '));
        }
    }
}

int main(int argc, char** argv) {
    if(argc > 1) return validate(argv[1], argc > 2 ? argv[2] : NULL);
    FcReceiver rx = {0};
    assert(!feed(&rx, "noise\n{\"v\":1,"));
    assert(feed(&rx, "\"type\":\"status\"}\r\n"));
    assert(!feed(&rx, "{\"v\":1,\"type\":\"ok\",\"v\":1}\n"));
    assert(!feed(&rx, "{\"v\":2,\"type\":\"ok\"}\n"));
    assert(!feed(&rx, "{\"v\":1,\"type\":\"ok\",}\n"));
    for(size_t i = 0; i < 515; i++)
        assert(!fc_receive(&rx, 'a'));
    assert(!feed(&rx, "{\"v\":1,\"type\":\"status\"}\n"));
    assert(rx.dropped == 5);
    assert(fc_input(NULL, FcOk) && !strcmp(sent, "{\"v\":1,\"type\":\"input\",\"key\":\"ok\"}\n"));
    assert(!fc_input(NULL, (FcKey)31));
    assert(fc_launch(NULL, 3, true) && strstr(sent, "\"index\":3,\"confirm\":true"));
    assert(fc_local(NULL, "000123") && !fc_local(NULL, "123\n45"));
    uint8_t data[FC_CHUNK] = {0xff, 0xff, 0xff};
    assert(!fc_chunk(NULL, 0, data, FC_CHUNK + 1));
    assert(fc_chunk(NULL, 0, data, FC_CHUNK) && feed(&rx, sent));
    assert(fc_chunk(NULL, 17, data, 1) && strstr(sent, "\"data\":\"/w==\""));
    assert(fc_chunk(NULL, 17, data, 2) && strstr(sent, "\"data\":\"//8=\""));
    assert(fc_chunk(NULL, 17, data, 3) && strstr(sent, "\"data\":\"////\""));
    assert(fc_sample(NULL, -87) && strstr(sent, "433920000") && strstr(sent, "-87"));
    assert(!fc_sample(NULL, 1) && !fc_sample(NULL, -141));
    assert(fc_local_at(NULL, "000123", "192.168.10.2") && strstr(sent, "\"host\":\"192.168.10.2\""));
    assert(!fc_local_at(NULL, "000123", "192.168.10.2\""));
    assert(!fc_local_at(NULL, "000123", "receiver.example"));
    assert(fc_change_mode(NULL, true) && strstr(sent, "\"mode\":\"local\",\"confirm\":true"));
    assert(fc_change_mode(NULL, false) && strstr(sent, "\"mode\":\"hybrid\""));
    assert(fc_command(NULL, FcTracks) && strstr(sent, "Selected MP3"));
    assert(feed(&rx, "{\"v\":1,\"type\":\"request\",\"action\":\"pair\",\"player\":2}\n"));
    assert(fc_request(&rx.event) == PairPad);
    assert(feed(&rx, "{\"v\":1,\"type\":\"request\",\"action\":\"forget\",\"player\":1}\n"));
    assert(fc_request(&rx.event) == None);
    assert(feed(&rx, "{\"v\":1,\"type\":\"request\",\"action\":\"scan\",\"band\":\"subghz\"}\n"));
    assert(fc_request(&rx.event) == Sample);
    assert(feed(&rx, "{\"v\":1,\"type\":\"request\",\"action\":\"player\",\"command\":\"play\","
                     "\"id\":\"/ext/example\"}\n"));
    assert(fc_request(&rx.event) == None);
    char copy[sizeof demo];
    memcpy(copy, demo, sizeof demo);
    FcJson doc;
    FcPackage pkg = {0};
    assert(fc_parse(&doc, copy, sizeof copy - 1) && fc_package(&doc, &pkg));
    assert(fc_input(NULL, FcPlayPause) && strstr(sent, "playpause"));
    guide();
    phone();
    test_store();
    transfers();
    audio_requests();
    puts("wire and transfer tests passed");
    return 0;
}
