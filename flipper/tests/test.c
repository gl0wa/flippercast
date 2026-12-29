#include "../client/wire.h"
#include "../launcher/package.h"
#include "../launcher/request.h"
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

static void transfers(void) {
    FcTransfer t;
    uint8_t bytes[FC_CHUNK] = {0};
    const char* sha = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    assert(!fc_start(&t, NULL, 0, 16385, sha));
    assert(fc_start(&t, NULL, 0, 3, sha));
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
    test_store();
    transfers();
    puts("wire and transfer tests passed");
    return 0;
}
