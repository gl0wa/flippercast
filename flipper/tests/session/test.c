// Drive the production event, input, redraw and timeout handlers with a fake
// clock, UART, scanner and SD. No firmware or hardware is needed.
#include "../../launcher/main.c"
#include "../../launcher/store.h"
#include "../../example/show.c"
#include <assert.h>

typedef struct {
    uint8_t bytes[2200];
    size_t size;
} Slot;
struct Storage {
    Slot slots[2];
    bool short_write, fail_sync, fail_read, corrupt_write;
    unsigned writes;
};
struct File {
    Storage* storage;
    Slot* slot;
    bool open;
};
struct FcMusicIndex {
    bool listed;
};

static uint32_t now;
static unsigned indexes;
static size_t heap = 65536;
static char output[4096];
static bool manual, confirm;
static const char** replies;

uint32_t furi_get_tick(void) {
    return now;
}
size_t memmgr_get_free_heap(void) {
    return heap;
}
size_t memmgr_heap_get_max_free_block(void) {
    return heap;
}
FcClient* fc_open(void) {
    return NULL;
}
void fc_close(FcClient* c) {
    UNUSED(c);
}
const FcJson* fc_poll(FcClient* c) {
    UNUSED(c);
    static FcReceiver rx;
    assert(replies && *replies);
    const char* line = *replies++;
    while(*line)
        assert(!fc_receive(&rx, *line++));
    assert(fc_receive(&rx, '\n'));
    return &rx.event;
}
uint32_t fc_dropped(FcClient* c) {
    UNUSED(c);
    return 0;
}

bool fc_write(FcClient* client, const char* line, size_t size) {
    UNUSED(client);
    assert(size && size <= 501 && line[size - 1] == '\n' && !memchr(line, '\n', size - 1));
    size_t used = strlen(output);
    assert(used + size < sizeof output);
    memcpy(output + used, line, size);
    output[used + size] = 0;
    return true;
}

static Slot* lookup(Storage* s, const char* path) {
    if(!strcmp(path, FC_ROOT "/tv-apps.0")) return s->slots;
    assert(!strcmp(path, FC_ROOT "/tv-apps.1"));
    return s->slots + 1;
}

bool storage_simply_mkdir(Storage* s, const char* path) {
    assert(s && (!strcmp(path, FC_ROOT) || !strcmp(path, "/ext/apps_data")));
    return true;
}
FS_Error storage_common_stat(Storage* s, const char* path, FileInfo* info) {
    assert(!info);
    return lookup(s, path)->size ? FSE_OK : FSE_NOT_EXIST;
}
FS_Error storage_common_remove(Storage* s, const char* path) {
    lookup(s, path)->size = 0;
    return FSE_OK;
}
File* storage_file_alloc(Storage* s) {
    File* file = calloc(1, sizeof *file);
    file->storage = s;
    return file;
}
void storage_file_free(File* f) {
    assert(!f->open);
    free(f);
}
bool storage_file_open(File* f, const char* path, FS_AccessMode mode, FS_OpenMode how) {
    assert(!f->open);
    f->slot = lookup(f->storage, path);
    if(mode == FSAM_READ)
        assert(how == FSOM_OPEN_EXISTING && f->slot->size);
    else
        assert(how == FSOM_CREATE_ALWAYS);
    f->open = true;
    return true;
}
bool storage_file_close(File* f) {
    assert(f->open);
    f->open = false;
    f->slot = NULL;
    return true;
}
uint64_t storage_file_size(File* f) {
    return f->slot->size;
}
FS_Error storage_file_get_error(File* f) {
    assert(f->open);
    return FSE_OK;
}
bool storage_file_sync(File* f) {
    return !f->storage->fail_sync;
}
bool storage_file_seek(File* f, uint32_t offset, bool absolute) {
    return f->open && absolute && offset < 100;
}
size_t storage_file_read(File* f, void* data, size_t n) {
    assert(f->open);
    if(f->storage->fail_read) return 0;
    if(f->slot) {
        assert(n == f->slot->size);
        memcpy(data, f->slot->bytes, n);
    } else {
        memset(data, 0, n);
    }
    return n;
}
size_t storage_file_write(File* f, const void* data, size_t n) {
    assert(f->open && n <= sizeof f->slot->bytes);
    ++f->storage->writes;
    if(f->storage->short_write) --n;
    memcpy(f->slot->bytes, data, n);
    if(f->storage->corrupt_write) f->slot->bytes[n - 1] ^= 1;
    return f->slot->size = n;
}

FcMusicIndex* fc_music_alloc(Storage* s) {
    assert(s && indexes == 0);
    ++indexes;
    return calloc(1, sizeof(FcMusicIndex));
}
void fc_music_free(FcMusicIndex* index) {
    assert(index && indexes == 1);
    --indexes;
    free(index);
}
bool fc_music_page(FcMusicIndex* index, unsigned page, unsigned seq, char* out, size_t cap) {
    assert(index && cap == 512);
    if(page > 1) return false;
    index->listed = true;
    snprintf(out, cap,
             "{\"v\":1,\"type\":\"music\",\"seq\":%u,\"status\":\"page\","
             "\"page\":%u,\"more\":false,\"items\":[]}",
             seq, page);
    return true;
}
bool fc_music_open(FcMusicIndex* index, unsigned id, File* f, uint32_t* size) {
    assert(index && !f->open);
    if(!index->listed || id != 3) return false;
    f->open = true;
    *size = 100;
    return true;
}
bool fc_browse(FcSD* sd, FcBrowse action) {
    assert(action == FcMusic && !sd->file->open);
    sd->music = sd->file->open = manual = true;
    sd->size = 100;
    return true;
}
bool fc_confirm(DialogsApp* dialogs, const char* title, const char* text, const char* action) {
    UNUSED(dialogs);
    assert(*title && *text && *action);
    return confirm;
}

static void receive(App* a, const char* line) {
    FcReceiver rx = {0};
    output[0] = 0;
    while(*line)
        assert(!fc_receive(&rx, *line++));
    assert(fc_receive(&rx, '\n'));
    event(a, &rx.event);
}
static void connected(App* a, unsigned session) {
    char line[256];
    snprintf(line, sizeof line,
             "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"playing\":true,"
             "\"mode\":\"hybrid\",\"session\":%u}",
             session);
    receive(a, line);
}
static void press(App* a, InputKey key, InputType type) {
    output[0] = 0;
    assert(keypress(a, (InputEvent){.key = key, .type = type}));
}
#define MUSIC "{\"v\":1,\"type\":\"request\",\"action\":\"music\","
#define LIST MUSIC "\"command\":\"list\",\"page\":0,\"seq\":1}"
#define PLAY MUSIC "\"command\":\"play\",\"id\":3,\"seq\":2}"
#define CLOSE MUSIC "\"command\":\"close\",\"seq\":3}"
#define LIB "{\"v\":1,\"type\":\"request\",\"action\":\"library\","
#define PAGE LIB "\"command\":\"list\",\"page\":0}"
#define STATUS(x) assert(strstr(output, "\"status\":\"" x "\""))

static void allow(App* a) {
    receive(a, LIST);
    STATUS("waiting");
    assert(!indexes);
    press(a, InputKeyOk, InputTypeLong); // Pre-existing key before first redraw
    assert(!indexes);
    redraw(a);
    assert(strstr(a->screen.title, "Share"));
    press(a, InputKeyRight, InputTypeShort);
    assert(strstr(output, "\"right\""));
    press(a, InputKeyOk, InputTypeLong);
    STATUS("page");
    assert(indexes == 1 && a->sharing == Allowed);
}

static void remote(App* a) {
    connected(a, 11);
    receive(a, LIST);
    STATUS("busy");
    press(a, InputKeyOk, InputTypeShort);
    assert(a->page == Remote);
    receive(a, PLAY);
    STATUS("denied");
    receive(a, MUSIC "\"command\":\"list\",\"seq\":1,\"page\":0,\"path\":\"x\"}");
    STATUS("error");
    receive(a, MUSIC "\"command\":\"list\",\"seq\":65536,\"page\":0}");
    assert(!*output && !indexes);
    receive(a, LIST);
    redraw(a);
    press(a, InputKeyBack, InputTypeShort);
    STATUS("denied");
    receive(a, LIST);
    STATUS("denied");
    assert(!indexes);

    connected(a, 12);
    allow(a);
    connected(a, 12);
    receive(a, MUSIC "\"command\":\"list\",\"page\":1,\"seq\":65535}");
    STATUS("page");
    assert(strstr(output, "\"seq\":65535"));
    receive(a, MUSIC "\"command\":\"play\",\"id\":4,\"seq\":2}");
    STATUS("missing");
    receive(a, PLAY);
    STATUS("playing");
    assert(strstr(output, "\"begin\"") &&
           strstr(output, "\"playing\"") < strstr(output, "\"begin\""));
    assert(a->page == Remote && a->tx.seekable && a->sd.file->open);
    receive(a, PAGE);
    STATUS("page");
    assert(a->tx.seekable && a->sd.file->open);
    receive(a, "{\"v\":1,\"type\":\"audio_get\",\"offset\":9,\"count\":20}");
    assert(strstr(output, "\"chunk\"") && a->tx.sent == 29);
    for(unsigned key = InputKeyUp; key <= InputKeyBack; ++key) {
        press(a, key, InputTypeShort);
        assert(strstr(output, "\"input\"") && a->page == Remote && a->tx.music);
    }
    receive(a, PLAY);
    assert(strstr(output, "\"abort\"") && strstr(output, "\"begin\"") && a->tx.sent == 0);
    receive(a, CLOSE);
    STATUS("closed");
    assert(!a->sd.file->open && !a->tx.size && indexes);
    receive(a, PLAY);
    receive(a, "{\"v\":1,\"type\":\"audio_get\",\"offset\":100,\"count\":1}");
    STATUS("error");
    assert(a->page == Remote && !a->tx.size);
    receive(a, PLAY);
    press(a, InputKeyBack, InputTypeLong);
    assert(a->page == Home && a->tx.music);
    receive(a, "{\"v\":1,\"type\":\"audio_get\",\"offset\":0,\"count\":2}");
    assert(a->tx.sent == 2 && a->page == Home);
    connected(a, 13);
    assert(!indexes && !a->tx.size && !a->sd.file->open && strstr(output, "\"abort\""));
    press(a, InputKeyOk, InputTypeShort);
    allow(a);
    receive(a, PLAY);
    for(unsigned i = 0; i < 13; ++i) {
        now += 5000;
        connected(a, 13);
        tick(a);
    }
    STATUS("error");
    assert(!a->tx.size && indexes);
    now += 10001;
    receive(a, PLAY); // Non-status input must not renew a stale session
    assert(!*output && !indexes && !a->playing);

    connected(a, 14);
    receive(a, LIST);
    for(unsigned i = 0; i < 6; ++i) {
        now += 5000;
        connected(a, 14);
        tick(a);
    }
    STATUS("denied");
    connected(a, 15);
    allow(a);
    receive(a, PLAY);
    receive(a, "{\"v\":1,\"type\":\"restarting\"}");
    assert(!a->playing && !indexes && !a->sd.file->open);
    a->page = Remote;
    connected(a, 0);
    receive(a, LIST);
    STATUS("unsupported");
    receive(a, "{\"v\":1,\"type\":\"request\",\"action\":\"player\",\"command\":\"list\"}");
    assert(!manual);
    press(a, InputKeyOk, InputTypeLong);
    assert(manual && a->reviewed && !a->tx.size);
    connected(a, 0);
    assert(a->page == Remote && a->tx.music && !indexes);
    end_session(a);
    assert(!a->sd.file->open && strstr(output, "\"abort\""));

    connected(a, 16);
    browse(a, FcMusic);
    assert(a->reviewed && a->sd.file->open);
    connected(a, 17);
    assert(!a->reviewed && !a->sd.file->open && !strstr(output, "\"begin\""));
    a->page = Remote;
    browse(a, FcMusic);
    now += 4001;
    tick(a);
    assert(!a->reviewed && !a->sd.file->open && !a->playing);

    connected(a, 18);
    a->page = Upload;
    a->tx = (FcTransfer){.size = 100, .since = now};
    a->sd.file->open = true;
    receive(a, LIST);
    STATUS("busy");
    receive(a, CLOSE);
    STATUS("closed");
    assert(a->tx.size == 100 && a->sd.file->open && !indexes);
    end_session(a);
    assert(!a->sd.file->open);

    connected(a, 19);
    a->page = Remote;
    allow(a);
    receive(a, PLAY);
    receive(a, "{\"v\":1,\"type\":\"audio_closed\"}");
    STATUS("closed");
    assert(!a->tx.size && indexes && a->page == Remote);
    receive(a, PLAY);
    receive(a, "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"playing\":false,"
               "\"mode\":\"hybrid\",\"session\":0}");
    assert(!a->sd.file->open && !indexes && !a->playing);
    receive(a, "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"playing\":true,"
               "\"mode\":\"local\",\"session\":19}");
    receive(a, LIST);
    assert(!*output && !a->playing && !a->session);
    receive(a, PAGE);
    assert(!*output);
    end_session(a);
}

#define IDLE "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"mode\":\"hybrid\",\"playing\":false}"
#define LEGACY "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"mode\":\"local\",\"playing\":false}"
#define OLD_SESSION "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"mode\":\"local\",\"playing\":true,\"session\":13}"

static void example_cast_only(void) {
    const char* active = "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"mode\":\"hybrid\",\"playing\":true}";
    const char* events[] = {OLD_SESSION, LEGACY, IDLE, active, OLD_SESSION, NULL};
    replies = events;
    for(int i = 0; i < 2; ++i) {
        output[0] = 0;
        show(NULL);
        assert(strstr(output, "\"status\"") && !strstr(output, "\"launch\"") && !strstr(output, "\"begin\""));
    }
    output[0] = 0;
    show(NULL);
    assert(strstr(output, "\"launch\"") && !strstr(output, "confirm") && strstr(output, "\"begin\""));
    assert(strstr(output, "\"abort\"") && !*replies);
    replies = NULL;
}

static void cast_only(void) {
    Storage storage = {0};
    App a = {.sd = {.storage = &storage}};
    receive(&a, OLD_SESSION);
    assert(!a.playing && !a.session && connection(&a) == StopOld);
    receive(&a, "{\"v\":1,\"type\":\"sd_offer\",\"size\":32,\"sha256\":"
                "\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}");
    assert(!*output);
    redraw(&a);
    assert(!strcmp(a.screen.title, "FlipperCast") && !strcmp(a.screen.row[0], "Connect to TV"));
    for(unsigned i = 0; i < ItemCount; ++i) {
        assert(!strstr(items[i], "local") && !strstr(items[i], "phone") && !strstr(items[i], "mode"));
    }
    press(&a, InputKeyOk, InputTypeShort);
    press(&a, InputKeyOk, InputTypeShort);
    assert(a.page == Guide && !*output);
    confirm = true;
    press(&a, InputKeyOk, InputTypeShort);
    assert(strstr(output, "\"stop\"") && !strstr(output, "\"mode\""));
    receive(&a, LEGACY);
    assert(connection(&a) == RestoreCast);
    confirm = false;
    press(&a, InputKeyOk, InputTypeShort);
    assert(!*output);
    confirm = true;
    press(&a, InputKeyOk, InputTypeShort);
    assert(strstr(output, "\"mode\":\"hybrid\",\"confirm\":true"));
    confirm = false;
    receive(&a, "{\"v\":1,\"type\":\"error\",\"code\":\"USB setup needed\"}");
    receive(&a, LEGACY);
    redraw(&a);
    assert(connection(&a) == SetupUsb && strstr(a.screen.row[0], "USB"));
    press(&a, InputKeyOk, InputTypeShort);
    assert(strstr(output, "\"status\"") && !strstr(output, "\"mode\""));
    receive(&a, "{\"v\":1,\"type\":\"status\",\"mode\":\"setup\",\"wifi\":false}");
    assert(connection(&a) == SetupUsb);
    receive(&a, LEGACY);
    press(&a, InputKeyBack, InputTypeShort);
    a.item = Find;
    press(&a, InputKeyOk, InputTypeShort);
    assert(a.page == Guide && !*output);
    confirm = true;
    press(&a, InputKeyOk, InputTypeShort);
    confirm = false;
    receive(&a, "{\"v\":1,\"type\":\"restarting\"}");
    assert(connection(&a) == CheckBoard && a.page == Restarting);
    receive(&a, IDLE);
    tick(&a);
    assert(a.page == Guide && connection(&a) == FindCast);
    press(&a, InputKeyOk, InputTypeShort);
    assert(a.page == Discover && strstr(output, "\"discover\""));
    receive(&a, LEGACY);
    press(&a, InputKeyOk, InputTypeShort);
    assert(a.page == Guide && !*output);

    connected(&a, 13);
    a.page = Remote;
    allow(&a);
    receive(&a, OLD_SESSION);
    assert(!indexes && !a.playing && a.sharing == Unasked);
    receive(&a, "{\"v\":1,\"type\":\"request\",\"action\":\"scan\",\"band\":\"subghz\"}");
    assert(!a.request && !*output);
    press(&a, InputKeyRight, InputTypeShort);
    assert(a.page == Guide && !*output);
    connected(&a, 14);
    receive(&a, "{\"v\":1,\"type\":\"status\",\"wifi\":true,\"playing\":true,\"session\":14}");
    assert(!a.playing && connection(&a) == SetupUsb);
}

static void select_tv(App* a) {
    receive(a, IDLE);
    discover(a);
    receive(a, "{\"v\":1,\"type\":\"tv\",\"index\":0,\"name\":\"Room\"}");
    press(a, InputKeyOk, InputTypeShort);
    assert(a->waiting && strstr(output, "\"launch\"") && !strstr(output, "confirm"));
}

static void cast_launch(void) {
    App a = {0};
    select_tv(&a);
    receive(&a, "{\"v\":1,\"type\":\"error\",\"code\":\"connect\"}");
    redraw(&a);
    assert(a.page == Reconnect && strstr(a.screen.row[1], "Wi-Fi") && a.issue == NoIssue);
    assert(!strstr(a.screen.row[0], "pin") && !strstr(a.screen.row[1], "pin"));
    select_tv(&a);
    receive(&a, "{\"v\":1,\"type\":\"error\",\"code\":\"certificate\"}");
    redraw(&a);
    assert(!strcmp(a.screen.title, "TV not verified") && strstr(a.screen.row[1], "USB"));
    connected(&a, 75);
    a.page = Remote;
    receive(&a, "{\"v\":1,\"type\":\"error\",\"code\":\"certificate\"}");
    tick(&a);
    assert(a.page == Reconnect && !a.playing && a.issue == CertificateError);
    for(int i = 0; i < 4; ++i) {
        select_tv(&a);
        receive(&a, "{\"v\":1,\"type\":\"error\",\"code\":\"replace\"}");
        press(&a, InputKeyOk, InputTypeShort);
        assert(a.page == Replace && !*output); // Never confirm before showing the prompt.
        redraw(&a);
        assert(!strcmp(a.screen.row[0], "Room") && strstr(a.screen.row[2], "5.5"));
        now += 4500;
        redraw(&a);
        assert(strstr(a.screen.row[2], "1.0"));
        if(i == 0) {
            press(&a, InputKeyBack, InputTypeShort);
            assert(a.page == Home && !*output);
        } else if(i == 1) {
            now += 1000;
            press(&a, InputKeyOk, InputTypeShort);
            assert(!*output);
            tick(&a);
            assert(a.page == Reconnect && !strstr(output, "confirm"));
            redraw(&a);
            assert(strstr(a.screen.row[1], "5.5"));
        } else if(i == 2) {
            receive(&a, LEGACY);
            press(&a, InputKeyOk, InputTypeShort);
            assert(!*output);
        } else {
            press(&a, InputKeyOk, InputTypeShort);
            assert(strstr(output, "\"index\":0,\"confirm\":true"));
            connected(&a, 77);
            assert(a.page == Remote);
        }
    }
}

static void change(App* a, const char* command, unsigned id) {
    char line[256];
    snprintf(line, sizeof line, LIB "\"command\":\"%s\",\"sha256\":\"%064x\"}", command, id);
    receive(a, line);
}

static void library(App* a) {
    Storage* s = a->sd.storage;
    a->page = Home;
    receive(a, PAGE);
    assert(!*output);
    connected(a, 20);
    receive(a, PAGE);
    assert(strstr(output, "\"hashes\":[]"));
    receive(a, LIB "\"command\":\"save\",\"sha256\":\"*\"}");
    assert(!*output);
    receive(a, LIB "\"command\":\"save\",\"sha256\":"
                   "\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"}");
    assert(!*output && !s->writes);
    for(unsigned i = 1; i <= 6; ++i) {
        change(a, "save", i);
        STATUS("saved");
    }
    change(a, "save", 6);
    assert(s->writes == 6);
    end_session(a);
    connected(a, 21);
    receive(a, PAGE);
    assert(strstr(output, "\"more\":true") && strstr(output, "005\"") && !strstr(output, "006\""));
    receive(a, LIB "\"command\":\"list\",\"page\":1}");
    assert(strstr(output, "006\"") && strstr(output, "\"more\":false"));
    change(a, "remove", 2);
    STATUS("removed");
    change(a, "remove", 2);
    assert(s->writes == 7);
    receive(a, PAGE);
    assert(!strstr(output, "002\"") && strstr(output, "006\"") && strstr(output, "\"more\":false"));

    s->short_write = true;
    change(a, "save", 7);
    STATUS("error");
    s->short_write = false;
    s->fail_sync = true;
    change(a, "remove", 1);
    STATUS("error");
    s->fail_sync = false;
    s->corrupt_write = true;
    change(a, "remove", 1);
    STATUS("error");
    s->corrupt_write = false;
    s->fail_read = true;
    receive(a, PAGE);
    assert(!*output);
    change(a, "remove", 1);
    STATUS("error");
    s->fail_read = false;
    heap = 512;
    change(a, "remove", 1);
    STATUS("error");
    heap = 65536;
    receive(a, PAGE);
    assert(strstr(output, "001\"") && strstr(output, "\"more\":false"));
    change(a, "save", 7);
    STATUS("saved");
    s->slots[1].bytes[4] ^= 1; // Damaged newest snapshot, recover the other
    receive(a, PAGE);
    assert(strstr(output, "001\"") && strstr(output, "\"more\":false"));
    for(unsigned i = 7; i <= 65; ++i) {
        change(a, "save", i);
        STATUS("saved");
    }
    change(a, "save", 66);
    STATUS("error");
    change(a, "remove", 65);
    STATUS("removed");
    change(a, "save", 66);
    STATUS("saved");
    end_session(a);
}

static void remote_recovery(void) {
    App a = {.page = Discover, .count = 2, .choice = 1};
    connected(&a, 11);
    press(&a, InputKeyOk, InputTypeShort);
    assert(a.page == Guide && !a.waiting && !*output);
    press(&a, InputKeyOk, InputTypeShort);
    assert(a.page == Remote);
    receive(&a, "{\"v\":1,\"type\":\"state\",\"screen\":\"discover\",\"focus\":49}");
    assert(!strcmp(a.last, "Browse TV apps"));
    now += 10000;
    receive(&a, "{\"v\":1,\"type\":\"pad\",\"player\":2}");
    tick(&a);
    assert(!a.wifi && a.page == Guide && connection(&a) == CheckBoard);
    const char* errors[] = {"disconnected", "not_connected", "offline"};
    for(unsigned i = 0; i < COUNT_OF(errors); i++) {
        connected(&a, i + 12);
        press(&a, InputKeyOk, InputTypeShort);
        assert(a.page == Remote);
        char frame[128];
        snprintf(frame, sizeof frame, "{\"v\":1,\"type\":\"error\",\"code\":\"%s\"}", errors[i]);
        receive(&a, frame);
        assert(a.page == Guide && !a.playing && strstr(output, "status"));
        press(&a, InputKeyOk, InputTypeShort);
        assert(a.page == Discover && strstr(output, "discover"));
        press(&a, InputKeyBack, InputTypeShort);
        a.page = Guide;
    }
}

int main(void) {
    example_cast_only();
    cast_only();
    cast_launch();
    remote_recovery();
    char frame[FC_FRAME];
    memset(frame, 'x', sizeof frame);
    frame[501] = 0;
    assert(!fc_reply(NULL, frame));
    frame[500] = 0;
    assert(fc_reply(NULL, frame) && strlen(output) == 501);
    frame[499] = '\r';
    assert(!fc_reply(NULL, frame));
    Storage s = {0};
    File file = {.storage = &s};
    App app = {.sd = {.storage = &s, .file = &file}};
    // The sample prompt must never stop the UART heartbeat, allow a
    // queued OK to confirm unseen, or survive a transport change.
    App radio = {.page = Remote};
    const char* request = "{\"v\":1,\"type\":\"request\",\"action\":\"scan\",\"band\":\"subghz\"}";
    for(int i = 0; i < 4; i++) {
        connected(&radio, 42);
        receive(&radio, request);
        press(&radio, InputKeyOk, InputTypeLong);
        press(&radio, InputKeyOk, InputTypeShort);
        assert(radio.reviewing_sample && !*output);
        redraw(&radio);
        assert(radio.sample_visible);
        now += 5000;
        connected(&radio, 42);
        tick(&radio);
        assert(radio.sample_visible);
        if(i == 0) connected(&radio, 43);
        if(i == 1) press(&radio, InputKeyBack, InputTypeShort);
        if(i == 2) {
            now += 10000;
            connected(&radio, 42);
            tick(&radio);
        }
        if(i == 3) {
            press(&radio, InputKeyOk, InputTypeShort);
            assert(strstr(output, "subghz") && strstr(output, "-80"));
        }
        assert(!radio.reviewing_sample && !radio.sample_visible && !radio.request);
        assert(radio.readings == (i == 3));
    }
    remote(&app);
    library(&app);
    assert(!indexes && !file.open);
    puts("Cast recovery, replacement, consent, session and SD bookmark tests passed");
}
