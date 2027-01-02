#include "sd.h"
#include "bookmarks.h"
#include "music.h"
#include "../client/wire.h"
#include "guide.h"
#include "request.h"
#include <subghz/devices/cc1101_configs.h>
#include <furi_hal.h>
#include "../client/transfer.h"
#include <core/memmgr_heap.h>
#include <gui/gui.h>
#include <input/input.h>
#include <stdio.h>
#include <string.h>

enum { MaxTvs = 8 };
typedef enum { Unasked, Asking, Allowed, Denied } Sharing;
typedef enum {
    Home,
    Guide,
    Reconnect,
    Remote,
    Discover,
    Code,
    Replace,
    Hub,
    PadTest,
    Diagnostics,
    Survey,
    Rssi,
    Checking,
    Upload,
    Inbox,
    Message
} Page;
typedef enum {
    Control,
    Find,
    Audio,
    Installed,
    Install,
    Controller,
    Wireless,
    Info,
    Stop,
    SubGhz,
    SwitchMode,
    Local,
    Receive,
    ItemCount
} Item;
static const char* const items[ItemCount] = {
    [Control] = "TV remote",         [Find] = "Find Cast TVs",
    [Audio] = "Stream MP3",          [Installed] = "Installed apps",
    [Install] = "Install from SD",   [Controller] = "Controller hub",
    [Wireless] = "Wi-Fi survey",     [Info] = "Diagnostics",
    [Stop] = "Stop session",         [SubGhz] = "Sub-GHz RSSI",
    [SwitchMode] = "Switch TV mode", [Local] = "Pair local TV",
    [Receive] = "Receive from phone"};

typedef struct {
    int axes[4];
    unsigned buttons;
    bool connected;
} Pad;

typedef struct {
    bool diagram;
    Pad pad;
    char title[RowWidth];
    char row[4][RowWidth];
    int selected;
    unsigned position, total;
    bool online;
} Screen;

typedef struct {
    FcClient* client;
    FuriMessageQueue* keys;
    FuriMutex* lock;
    Screen screen;
    ViewPort* port;
    FcSD sd;
    FcTransfer tx;
    uint32_t session, last_status;
    FcMusicIndex* index;
    Sharing sharing;
    bool prompt_visible;
    bool reviewed;
    uint32_t reviewed_at;
    unsigned list_seq, list_page, track_seq;
    uint32_t asked;
    FcInbox inbox;
    bool offer_visible;
    Page page;
    unsigned item;
    char tv[MaxTvs][RowWidth];
    int choice, count;
    char code[7], ticket[7], local_host[16];
    unsigned cursor;
    char mode[12], cast[16], ble[16], last[RowWidth];
    bool wifi, playing, found, waiting, retry_code, check_pin;
    Pad pad;
    int aps, peak, channel;
    uint32_t last_rx, last_query, launched, replace, pair, signal;
    bool paired_window;
    bool reviewing_sample, sample_visible;
    FcRequest request;
    uint32_t requested;
    int rssi[3];
    unsigned readings;
    uint32_t sampled;
    bool status_seen;
} App;

static void diagram(Canvas* canvas, const Pad* pad) {
    // Scale both sticks from the bridge's signed -1000..1000 range.
    for(unsigned i = 0; i < 2; i++) {
        int x = 19 + 38 * i;
        canvas_draw_rframe(canvas, x - 15, 18, 31, 31, 5);
        canvas_draw_line(canvas, x - 12, 33, x + 12, 33);
        canvas_draw_line(canvas, x, 21, x, 45);
        canvas_draw_disc(canvas, x + pad->axes[i * 2] * 11 / 1000,
                         33 + pad->axes[i * 2 + 1] * 11 / 1000, 3);
        canvas_draw_str(canvas, x - 11, 60, i ? "Right" : "Left");
    }
    static const char* const names[] = {"A/L3", "B/R3", "LB", "RB"};
    for(unsigned i = 0; i < 4; i++) {
        int y = 21 + i * 12;
        if(pad->buttons & (1u << i))
            canvas_draw_disc(canvas, 86, y, 4);
        else
            canvas_draw_circle(canvas, 86, y, 4);
        canvas_draw_str(canvas, 95, y + 3, names[i]);
    }
}

// The SDK measures the active font. Trim only the snapshot, never a TV address
// or other data used by the launcher. Keep UTF-8 characters intact.
static void fit(Canvas* canvas, char* text, unsigned width) {
    if(canvas_string_width(canvas, text) <= width) return;
    size_t n = strlen(text);
    do {
        while(n && ((unsigned char)text[--n] & 0xc0) == 0x80) {
        }
        text[n] = 0;
    } while(n && (n + 4 > RowWidth ||
                  canvas_string_width(canvas, text) + canvas_string_width(canvas, "...") > width));
    memcpy(text + n, "...", 4);
}

static void draw(Canvas* canvas, void* context) {
    App* a = context;
    furi_mutex_acquire(a->lock, FuriWaitForever);
    Screen s = a->screen;
    furi_mutex_release(a->lock);
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    fit(canvas, s.title, 114);
    canvas_draw_str(canvas, 2, 10, s.title);
    if(s.online)
        canvas_draw_disc(canvas, 122, 6, 3);
    else
        canvas_draw_circle(canvas, 122, 6, 3);
    canvas_draw_line(canvas, 0, 13, 127, 13);
    canvas_set_font(canvas, FontSecondary);
    if(s.diagram) {
        diagram(canvas, &s.pad);
        return;
    }
    if(s.total > 4) {
        canvas_draw_line(canvas, 125, 16, 125, 61);
        canvas_draw_box(canvas, 124, 16 + 38 * s.position / (s.total - 1), 3, 8);
    }
    for(int i = 0; i < 4; i++) {
        int y = 15 + i * 12;
        if(s.selected == i) {
            canvas_draw_rbox(canvas, 0, y, s.total > 4 ? 121 : 128, 12, 3);
            canvas_set_color(canvas, ColorWhite);
        }
        fit(canvas, s.row[i], s.total > 4 ? 114 : 120);
        canvas_draw_str(canvas, 4, y + 10, s.row[i]);
        canvas_set_color(canvas, ColorBlack);
    }
}

static void input(InputEvent* e, void* context) {
    App* a = context;
    if(e->type == InputTypeShort ||
       (e->type == InputTypeLong && (e->key == InputKeyBack || e->key == InputKeyOk)) ||
       (e->type == InputTypeRepeat && e->key <= InputKeyLeft))
        furi_message_queue_put(a->keys, e, 0);
}

static bool expired(uint32_t since, uint32_t ms) {
    return furi_get_tick() - since >= furi_ms_to_ticks(ms);
}

// Only bridge status establishes connectivity. Pad and scan events may continue offline.
static bool status_current(const App* a) {
    return a->status_seen && !expired(a->last_status, 10000);
}

static TvAction connection(const App* a) {
    return tv_action(status_current(a), a->wifi, a->playing, a->mode);
}

#define ROW(n, ...) snprintf(s.row[n], RowWidth, __VA_ARGS__)

static void redraw(App* a) {
    Screen s = {.selected = -1, .online = status_current(a)};
    a->prompt_visible = a->page == Remote && a->sharing == Asking;
    a->sample_visible = a->page == Remote && a->reviewing_sample;
    a->offer_visible = a->page == Inbox && a->inbox.size && !a->inbox.bytes;
    const char* title = "FlipperCast";
    switch(a->reviewed ? Checking : a->page) {
    case Checking:
        title = "Checking TV";
        ROW(0, "Waiting for bridge");
        ROW(3, "Back to cancel");
        break;
    case Home: {
        if(a->inbox.size) title = "Phone offer";
        s.total = ItemCount;
        s.position = a->item;
        int start = a->item > 3 ? a->item - 3 : 0;
        s.selected = a->item - start;
        for(int i = 0; i < 4; i++) {
            const char* label = items[start + i];
            if(start + i == Control && connection(a) != OpenRemote) label = "Connect to TV";
            if(start + i == Audio && a->tx.music) label = "Stop MP3";
            if(start + i == SwitchMode && (!strcmp(a->mode, "local") || !strcmp(a->mode, "hybrid")))
                label = !strcmp(a->mode, "local") ? "Switch to Cast" : "Switch to local TV";
            if(start + i == Find && strcmp(a->mode, "hybrid"))
                label = !strcmp(a->mode, "local") ? "Find local TVs" : "Find TVs";
            ROW(i, "%s", label);
        }
        break;
    }
    case Guide:
        title = tv_guide(connection(a), s.row);
        break;
    case Reconnect:
        title = a->retry_code ? "Pairing failed" : "TV unavailable";
        ROW(0, "%s", a->last);
        ROW(1, "%s",
            a->retry_code  ? "Check code on TV"
            : a->check_pin ? "Recheck TV TLS pin"
                           : "Check TV and Wi-Fi");
        ROW(2, "%s", a->retry_code ? "OK to enter code" : "OK to find TVs");
        ROW(3, "Back for menu");
        break;
    case Discover:
        if(a->waiting) {
            title = "Connecting...";
            ROW(0, "%s", a->tv[a->choice]);
            ROW(1, "Watch your TV");
            ROW(3, "Back for menu");
            break;
        }
        title = !strcmp(a->mode, "local") ? "Local TVs" : "Cast TVs";
        if(!a->count) {
            ROW(0, "%s", a->found ? "No TVs found" : "Searching...");
            ROW(1, "Use the same Wi-Fi");
            if(!strcmp(a->mode, "local")) ROW(2, "Show code on TV");
            ROW(3, "%s", a->found ? "OK retry  Back menu" : "Back for menu");
            break;
        }
        title = !strcmp(a->mode, "local") ? "OK to pair" : "OK to connect";
        s.total = a->count;
        s.position = a->choice;
        for(int i = 0, start = a->choice > 3 ? a->choice - 3 : 0; i < 4 && start + i < a->count;
            i++) {
            ROW(i, "%s", a->tv[start + i]);
            if(start + i == a->choice) s.selected = i;
        }
        break;
    case Remote:
        if(a->sample_visible) {
            title = "Receive only";
            ROW(0, "433.92 MHz RSSI");
            ROW(1, "Send once to TV?");
            ROW(2, "OK to sample");
            ROW(3, "Back to cancel");
            break;
        }
        if(a->prompt_visible) {
            title = "Share SD MP3s?";
            ROW(0, "Titles + playback");
            ROW(1, "This TV session only");
            ROW(2, "Hold OK to share");
            ROW(3, "Back to deny");
            break;
        }
        title = a->tx.music ? "TV remote / MP3" : "TV remote";
        ROW(0, "%s", *a->last ? a->last : "TV connected");
        if(a->request) {
            static const char* const descriptions[] = {
                "",           "Pair P2",      "Forget P2", "Cancel pairing", "Sub-GHz sample",
                "Choose MP3", "Choose SD app"};
            ROW(1, "TV: %s", descriptions[a->request]);
            ROW(2, "Hold OK to review");
        } else {
            ROW(1, "Arrows + OK select");
            ROW(2, "Tap Back to go back");
        }
        ROW(3, "Hold Back for menu");
        break;
    case Code:
        if(*a->ticket) {
            title = "Compare on TV";
            ROW(0, "Ticket  %s", a->ticket);
            ROW(1, "If it matches, use");
            ROW(2, "TV remote to accept");
            ROW(3, "Back for menu");
        } else if(a->waiting) {
            title = "Pairing...";
            ROW(0, "Waiting for ticket");
            ROW(1, "Keep TV code open");
            ROW(3, "Back for menu");
        } else {
            title = "Enter TV code";
            ROW(0, "Up/down change digit");
            tv_digits(s.row[1], a->code, a->cursor);
            ROW(2, "Left/right move");
            ROW(3, "OK pair  Back menu");
        }
        break;
    case Replace:
        title = "TV in use";
        ROW(0, "Replace current app?");
        ROW(2, "OK to confirm");
        ROW(3, "Back to cancel");
        break;
    case Hub:
        title = "Controller hub";
        ROW(0, "P1 Flipper  P2 %s", a->pad.connected ? "live" : a->ble);
        if(a->pad.connected) {
            ROW(1, "Down: P2 controls");
        } else if(a->paired_window) {
            ROW(1, "Pairing... %lus", 30UL - (furi_get_tick() - a->pair) / furi_ms_to_ticks(1000));
        } else
            ROW(1, "P2 via ESP BLE");
        ROW(2, "OK pair  Left cancel");
        ROW(3, "Right forget  Up P1");
        break;
    case PadTest:
        title = "P2 / ESP BLE";
        s.diagram = a->pad.connected && s.online;
        s.pad = a->pad;
        if(!s.diagram) {
            ROW(1, "P2 disconnected");
            ROW(3, "Back to pair");
        }
        break;
    case Rssi:
        title = "433.92 MHz RX";
        if(a->readings) {
            ROW(0, "RSSI %d dBm", a->rssi[0]);
            if(a->readings > 1) ROW(1, "Prior %d dBm", a->rssi[1]);
            if(a->readings > 2) ROW(2, "Prior %d dBm", a->rssi[2]);
            if(expired(a->sampled, 15000)) ROW(0, "Stale %d dBm", a->rssi[0]);
        } else
            ROW(0, "Receive only");
        ROW(3, "OK for one sample");
        break;
    case Survey:
        title = "Wi-Fi samples";
        if(a->signal) {
            ROW(0, "%d APs / strongest", a->aps);
            if(a->aps) ROW(1, "Ch %d   %d dBm", a->channel, a->peak);
            ROW(2, "%s", expired(a->signal, 15000) ? "Stale sample" : "Passive scan");
        } else
            ROW(0, "Waiting for board");
        ROW(3, "OK to scan again");
        break;
    case Diagnostics:
        title = "Diagnostics";
        ROW(0, "UART %s  drop %lu", s.online ? "live" : "idle",
            (unsigned long)fc_dropped(a->client));
        ROW(1, "%s / Wi-Fi %s", !strcmp(a->mode, "hybrid") ? "Cast" : a->mode,
            a->wifi ? "on" : "off");
        ROW(2, "TV %.10s BLE %.8s", a->cast, a->ble);
        if(a->check_pin)
            ROW(3, "Recheck TV TLS pin");
        else
            ROW(3, "%u KB free / OK poll", (unsigned)(memmgr_get_free_heap() / 1024));
        break;
    case Inbox:
        title = "From phone";
        if(a->inbox.bytes) {
            ROW(0, "Downloading to RAM");
            ROW(1, "%lu / %lu bytes", (unsigned long)a->inbox.offset, (unsigned long)a->inbox.size);
            ROW(2, "No SD writes yet");
            ROW(3, "Back to reject");
        } else if(a->inbox.size) {
            ROW(0, "%lu bytes", (unsigned long)a->inbox.size);
            ROW(1, "SHA %.12s", a->inbox.sha);
            ROW(2, "OK to download");
            ROW(3, "Left reject  Back exit");
        } else {
            ROW(0, "%s",
                a->playing && !strcmp(a->mode, "local") ? "No pending package"
                                                        : "Pair local TV first");
            ROW(1, "Offer from phone");
            ROW(2, "on the same TV");
            ROW(3, "Back for menu");
        }
        break;
    case Upload:
        title = "Sending app";
        if(a->tx.size < 1024)
            ROW(0, "%lu / %lu bytes", (unsigned long)a->tx.sent, (unsigned long)a->tx.size);
        else
            ROW(0, "%lu / %lu KB", (unsigned long)a->tx.sent / 1024,
                (unsigned long)a->tx.size / 1024);
        ROW(1, "%lu%% sent", (unsigned long)(((uint64_t)a->tx.sent * 100) / a->tx.size));
        ROW(2, "%s", a->tx.ending ? "Finishing..." : "Waiting for ACK");
        ROW(3, "Back to abort");
        break;
    case Message:
        ROW(0, "%s", a->last);
        ROW(2, "OK for diagnostics");
        ROW(3, "Back for menu");
        break;
    }
    snprintf(s.title, sizeof s.title, "%s", title);
    furi_mutex_acquire(a->lock, FuriWaitForever);
    a->screen = s;
    furi_mutex_release(a->lock);
    view_port_update(a->port);
}

static void message(App* a, const char* text) {
    snprintf(a->last, sizeof a->last, "%s", text);
    if(a->page == Code) {
        memset(a->code, 0, sizeof a->code);
        memset(a->ticket, 0, sizeof a->ticket);
    }
    a->waiting = false;
    a->retry_code = a->page == Code;
    a->page = a->retry_code || a->page == Discover || a->page == Replace ? Reconnect : Message;
}

static void inbox_finish(App* a, FcSdResult result, const char* text) {
    fc_sd_result(a->client, a->inbox.sha, result);
    free(a->inbox.bytes);
    a->inbox = (FcInbox){0};
    message(a, text);
}

static void inbox_start(App* a) {
    FcInbox* in = &a->inbox;
    if(!in->size || in->bytes || !a->playing || strcmp(a->mode, "local") ||
       expired(in->offered, 120000))
        return;
    if(in->size + 512 > memmgr_heap_get_max_free_block() ||
       in->size * 2 + 6500 > memmgr_get_free_heap()) {
        inbox_finish(a, FcFailedResult, "Not enough RAM");
        return;
    }
    uint8_t* bytes = malloc(in->size);
    if(!fc_download(in, a->client, bytes, in->size, furi_get_tick()))
        inbox_finish(a, FcFailedResult, "Download failed");
}

static void inbox_data(App* a, const FcJson* d) {
    FcInbox* in = &a->inbox;
    if(!in->bytes) return;
    if(expired(in->offered, 120000) || expired(in->requested, 10000) ||
       !fc_data(in, a->client, d, furi_get_tick())) {
        inbox_finish(a, FcFailedResult, "Bad data or timeout");
    } else if(in->offset == in->size) {
        FcSdResult result = fc_install_offer(&a->sd, in);
        inbox_finish(a, result,
                     result == FcInstalledResult  ? "Installed on SD"
                     : result == FcRejectedResult ? "Install rejected"
                                                  : "Install failed");
    }
}

static bool music_status(App* a, unsigned seq, const char* status) {
    char frame[FC_FRAME];
    snprintf(frame, sizeof frame, "{\"v\":1,\"type\":\"music\",\"seq\":%u,\"status\":\"%s\"}", seq,
             status);
    return fc_reply(a->client, frame);
}

static void stop_transfer(App* a, bool abort) {
    if(!a->tx.size) return;
    if(abort) fc_command(a->client, FcAbort);
    storage_file_close(a->sd.file);
    a->tx = (FcTransfer){0};
    a->track_seq = 0;
}

static void finish(App* a, bool success, const char* text) {
    bool music = a->tx.music;
    unsigned seq = a->track_seq;
    stop_transfer(a, !success);
    if(music) {
        if(seq) music_status(a, seq, success ? "closed" : "error");
        if(a->page == Remote) snprintf(a->last, sizeof a->last, "%s", text);
    } else {
        message(a, text);
        if(success) a->page = Remote;
    }
}

static void end_session(App* a) {
    stop_transfer(a, true);
    if(a->reviewed) {
        storage_file_close(a->sd.file);
        a->reviewed = false;
        message(a, "TV session changed");
    }
    if(a->page == Upload) message(a, "TV disconnected");
    if(a->index) fc_music_free(a->index);
    a->index = NULL;
    a->sharing = Unasked;
    a->sample_visible = a->reviewing_sample = false;
    a->prompt_visible = false;
    a->request = None;
    a->session = 0;
    a->playing = false;
    free(a->inbox.bytes);
    a->inbox = (FcInbox){0};
}

static bool seek_bytes(void* file, uint32_t offset) {
    return storage_file_seek(file, offset, true);
}

static bool read_bytes(void* file, uint8_t* data, size_t n) {
    return storage_file_read(file, data, n) == n;
}

static int number(const FcNode* n, int min, int max, int fallback) {
    int64_t x;
    return fc_number(n, &x) && x >= min && x <= max ? (int)x : fallback;
}

static void survey(App* a, const FcJson* d, const FcNode* channels) {
    if(channels->kind != '[') return;
    a->aps = 0;
    a->peak = -128;
    FC_EACH(d, v, channels) {
        if(v->kind != '[' || v->next - (v - d->nodes) != 4) continue;
        int ch = number(v + 1, 1, 14, 0);
        int aps = number(v + 2, 1, 255, 0);
        int rssi = number(v + 3, -127, 0, -128);
        if(!ch || !aps || rssi == -128) continue;
        a->aps += aps;
        if(rssi > a->peak) {
            a->peak = rssi;
            a->channel = ch;
        }
    }
    a->signal = furi_get_tick();
}

#define VALUE(k) fc_get(d, root, k)
#define TEXT(k) fc_str(VALUE(k))
#define TYPE(t) (!strcmp(type, t))
#define COPY(dest, src) snprintf(dest, sizeof(dest), "%s", src)

static void list_music(App* a, unsigned page, unsigned seq) {
    char frame[FC_FRAME];
    if(!a->index) a->index = fc_music_alloc(a->sd.storage);
    if(!a->index || !fc_music_page(a->index, page, seq, frame, 512) || !fc_reply(a->client, frame))
        music_status(a, seq, "error");
}

static void answer_share(App* a, bool approve) {
    a->sharing = approve ? Allowed : Denied;
    a->prompt_visible = false;
    if(approve)
        list_music(a, a->list_page, a->list_seq);
    else
        music_status(a, a->list_seq, "denied");
}

static void start_music(App* a, unsigned seq, uint32_t size) {
    if((seq && !music_status(a, seq, "playing")) || !fc_command(a->client, FcTracks) ||
       !fc_start_audio(&a->tx, a->client, furi_get_tick(), size)) {
        storage_file_close(a->sd.file);
        if(seq)
            music_status(a, seq, "error");
        else
            message(a, "Cannot start MP3");
        return;
    }
    a->track_seq = seq;
    if(!seq) a->page = Remote;
    if(a->page == Remote) COPY(a->last, "Playing MP3");
}

static void music_request(App* a, const FcJson* d) {
    const FcNode* root = d->nodes + 1;
    unsigned seq = number(VALUE("seq"), 1, UINT16_MAX, 0);
    if(!seq) return;
    const char* command = TEXT("command");
    bool list = !strcmp(command, "list"), play = !strcmp(command, "play");
    int page = number(VALUE("page"), 0, UINT16_MAX, -1);
    unsigned id = number(VALUE("id"), 1, UINT16_MAX, 0);
    const char* status;
    if(!a->session || strcmp(a->mode, "hybrid")) {
        status = "unsupported";
    } else if(!strcmp(command, "close") && d->used == 12) {
        if(a->tx.music) stop_transfer(a, true);
        status = "closed";
    } else if(d->used != 14 || !(list ? page >= 0 : play && id)) {
        status = "error";
    } else if(a->reviewed || a->inbox.bytes || (a->tx.size && !a->tx.music)) {
        status = "busy";
    } else if(a->sharing == Denied || (play && a->sharing != Allowed)) {
        status = "denied";
    } else if(a->sharing != Allowed) {
        if(a->page != Remote || a->request) {
            status = "busy";
        } else {
            if(a->sharing != Asking) {
                a->asked = furi_get_tick();
                a->sharing = Asking;
            }
            a->list_seq = seq;
            a->list_page = page;
            status = "waiting";
        }
    } else if(list) {
        list_music(a, page, seq);
        return;
    } else {
        if(a->tx.music) stop_transfer(a, true);
        uint32_t size;
        if(a->index && fc_music_open(a->index, id, a->sd.file, &size)) {
            start_music(a, seq, size);
            return;
        }
        status = "missing";
    }
    music_status(a, seq, status);
}

// A native file picker may occupy the event loop for minutes. Wait for a
// matching live bridge status before transmitting anything the user selected.
static void send_reviewed(App* a) {
    a->reviewed = false;
    if(a->sd.music) {
        start_music(a, 0, a->sd.size);
    } else if(fc_start(&a->tx, a->client, furi_get_tick(), a->sd.size, a->sd.package.sha)) {
        a->page = Upload;
    } else {
        storage_file_close(a->sd.file);
        message(a, "Cannot start");
    }
}

static void check_session(App* a) {
    if(a->reviewed ? expired(a->reviewed_at, 4000) : a->playing && expired(a->last_status, 10000))
        end_session(a);
}

static void event(App* a, const FcJson* d) {
    const FcNode* root = d->nodes + 1;
    const char* type = TEXT("type");
    check_session(a);
    a->last_rx = furi_get_tick();
    if(TYPE("sd_offer")) {
        // Queue only metadata. A TV, phone or serial peer cannot open a dialog.
        if(a->playing && !strcmp(a->mode, "local") && fc_offer(&a->inbox, d, a->last_rx))
            a->offer_visible = false;
        return;
    }
    if(TYPE("sd_data")) {
        inbox_data(a, d);
        return;
    }
    if(TYPE("error") && !strcmp(TEXT("code"), "sd_transfer")) {
        if(a->inbox.bytes) inbox_finish(a, FcFailedResult, "Phone transfer failed");
        return;
    }
    if(TYPE("restarting")) {
        end_session(a);
        message(a, "Bridge restarting");
        return;
    }
    if(TYPE("status")) {
        a->wifi = VALUE("wifi")->kind == 't';
        bool playing = a->wifi && VALUE("playing")->kind == 't';
        unsigned session = number(VALUE("session"), 1, INT32_MAX, 0);
        if(!playing || a->session != session || strcmp(a->mode, TEXT("mode"))) end_session(a);
        a->status_seen = true;
        a->last_status = a->last_rx;
        a->playing = playing;
        a->session = playing ? session : 0;
        if(playing || strcmp(TEXT("mode"), "hybrid")) a->check_pin = false;
        if(a->reviewed) send_reviewed(a);
        COPY(a->cast, TEXT("cast"));
        COPY(a->ble, TEXT("ble"));
        if(*TEXT("mode")) COPY(a->mode, TEXT("mode"));
        if(!a->wifi) {
            a->count = 0;
            a->choice = 0;
        }
        if(a->playing && ((a->page == Code && *a->ticket) || (a->page == Discover && a->waiting))) {
            a->page = Remote;
            a->waiting = false;
            memset(a->ticket, 0, sizeof a->ticket);
            COPY(a->last, "TV connected");
        }
    } else if(TYPE("state") && a->page == Remote) {
        const char* screen = TEXT("screen");
        const char* label = !strcmp(screen, "discover")  ? "Browse TV apps"
                            : !strcmp(screen, "installed") ? "Your apps"
                            : !strcmp(screen, "app")       ? "App open on TV"
                            : !strcmp(screen, "details")   ? "App details"
                            : !strcmp(screen, "confirm")   ? "Review on TV"
                                                           : "TV connected";
        COPY(a->last, label);
    } else if(TYPE("request") && a->playing && !strcmp(TEXT("action"), "library")) {
        char frame[FC_FRAME];
        if(a->session && !strcmp(a->mode, "hybrid") && fc_bookmarks(a->sd.storage, d, frame))
            fc_reply(a->client, frame);
    } else if(TYPE("request") && a->playing && !strcmp(TEXT("action"), "music")) {
        music_request(a, d);
    } else if(TYPE("request") && a->page == Remote && a->playing && a->sharing != Asking) {
        FcRequest r = fc_request(d);
        if(r && !a->request) {
            a->request = r;
            a->requested = furi_get_tick();
        }
    } else if(TYPE("tv") && a->page == Discover) {
        int index = number(VALUE("index"), 0, MaxTvs - 1, -1);
        if(index >= 0 && index <= a->count && *TEXT("name")) {
            COPY(a->tv[index], TEXT("name"));
            if(index == a->count) a->count++;
        }
    } else if(TYPE("discovered"))
        a->found = true;
    else if(TYPE("pending") && a->page == Code && a->waiting && !*a->ticket &&
            strlen(TEXT("ticket")) == 6) {
        a->launched = furi_get_tick();
        COPY(a->ticket, TEXT("ticket"));
        memset(a->code, 0, sizeof a->code);
    } else if(TYPE("signal") && !strcmp(TEXT("band"), "wifi"))
        survey(a, d, VALUE("channels"));
    else if(TYPE("pad") && number(VALUE("player"), 1, 4, 0) == 2) {
        const FcNode* axes = VALUE("axes");
        a->pad = (Pad){0};
        if(VALUE("connected")->kind == 't' && axes->kind == '[' &&
           axes->next - (axes - d->nodes) == 5) {
            a->paired_window = false;
            a->pad.connected = true;
            for(int i = 0; i < 4; i++)
                a->pad.axes[i] = number(axes + 1 + i, -1000, 1000, 0);
            a->pad.buttons = number(VALUE("buttons"), 0, 65535, 0);
        }
    } else if(TYPE("error")) {
        const char* code = *TEXT("code") ? TEXT("code") : "Bridge error";
        if(!strcmp(code, "connect")) a->check_pin = true;
        if(!strcmp(code, "disconnected") || !strcmp(code, "not_connected") ||
           !strcmp(code, "offline")) {
            bool remote = a->page == Remote;
            end_session(a);
            if(remote) {
                a->page = Guide;
                a->waiting = a->paired_window = false;
                fc_command(a->client, FcStatus);
                return;
            }
        }
        if(a->inbox.bytes)
            inbox_finish(a, FcFailedResult, code);
        else if(a->tx.size)
            finish(a, false, code);
        else if(a->page == Discover && a->waiting && !strcmp(code, "replace")) {
            a->page = Replace;
            a->replace = furi_get_tick();
        } else
            message(a, !strcmp(code, "no_ble")    ? "No BLE on this board"
                       : !strcmp(code, "connect") ? "Cast connect failed"
                                                  : code);
        a->waiting = false;
        a->paired_window = false;
    } else if(a->tx.size) {
        if(TYPE("audio_get")) {
            if(!fc_audio_get(&a->tx, a->client, furi_get_tick(), d, seek_bytes, read_bytes,
                             a->sd.file))
                finish(a, false, "SD or range error");
        } else if(TYPE("audio_alive") && a->tx.seekable) {
            a->tx.since = furi_get_tick();
        } else if(TYPE("audio_closed") && a->tx.seekable) {
            finish(a, true, "Audio URL expired");
        } else if(TYPE("ack")) {
            int64_t offset;
            if(!fc_number(VALUE("offset"), &offset) ||
               !fc_ack(&a->tx, a->client, furi_get_tick(), offset, read_bytes, a->sd.file))
                finish(a, false, "SD or offset error");
        } else if(TYPE("done")) {
            bool ok = fc_complete(&a->tx);
            finish(a, ok, ok ? "Sent. Check TV" : "Early completion");
        }
    }
}

static void browse(App* a, FcBrowse action) {
    if(a->tx.music) stop_transfer(a, true);
    if(!fc_browse(&a->sd, action)) return;
    if(!a->playing || !fc_command(a->client, FcStatus)) {
        storage_file_close(a->sd.file);
        message(a, "Connect to TV first");
        return;
    }
    a->reviewed = true;
    a->reviewed_at = a->last_query = furi_get_tick();
}

static void discover(App* a) {
    a->page = Discover;
    a->choice = a->count = 0;
    a->found = false;
    a->launched = furi_get_tick();
    a->waiting = false;
    fc_command(a->client, FcDiscover);
}

static void enter_code(App* a, const char* host) {
    if(strlen(host) >= sizeof a->local_host) {
        message(a, "Invalid TV address");
        return;
    }
    if(host != a->local_host) strcpy(a->local_host, host);
    a->cursor = 0;
    a->page = Code;
    a->waiting = false;
    COPY(a->code, "000000");
    memset(a->ticket, 0, sizeof a->ticket);
}

static void select_item(App* a) {
    switch(a->item) {
    case Control:
        a->page = connection(a) == OpenRemote ? Remote : Guide;
        COPY(a->last, "");
        break;
    case Find:
        if(a->playing)
            message(a, "Stop session first");
        else if(connection(a) == CheckBoard || connection(a) == CheckWifi)
            a->page = Guide;
        else
            discover(a);
        break;
    case SwitchMode: {
        bool local = !strcmp(a->mode, "hybrid");
        if(!a->wifi || a->playing || (!local && strcmp(a->mode, "local"))) {
            if(a->playing)
                message(a, "Stop session first");
            else
                a->page = Guide;
        } else if(fc_confirm(a->sd.dialogs, local ? "Use local TV?" : "Use Cast?",
                             local ? "TV app required.\nRestart bridge?"
                                   : "No TV app needed.\nRestart bridge?",
                             "Switch")) {
            fc_change_mode(a->client, local);
        }
        break;
    }
    case Local:
        if(connection(a) == CheckBoard || connection(a) == CheckWifi)
            a->page = Guide;
        else if(strcmp(a->mode, "local"))
            message(a, "Use Switch to local TV");
        else
            enter_code(a, "");
        break;
    case Installed:
        browse(a, FcInstalled);
        break;
    case Install:
        browse(a, FcInstall);
        break;
    case Audio:
        if(a->tx.music)
            stop_transfer(a, true);
        else if(connection(a) == OpenRemote)
            browse(a, FcMusic);
        else
            a->page = Guide;
        break;
    case Controller:
        a->page = Hub;
        fc_command(a->client, FcStatus);
        break;
    case Wireless:
        a->page = Survey;
        fc_command(a->client, FcScan);
        break;
    case Receive:
        a->page = Inbox;
        break;
    case SubGhz:
        a->page = Rssi;
        break;
    case Info:
        a->page = Diagnostics;
        fc_command(a->client, FcStatus);
        break;
    case Stop:
        if(fc_confirm(a->sd.dialogs, "Stop session?", "Disconnect from TV?", "Stop")) {
            end_session(a);
            fc_command(a->client, FcStop);
        }
        break;
    }
}

static void launch(App* a, bool confirm) {
    a->waiting = true;
    a->launched = furi_get_tick();
    a->page = Discover;
    a->check_pin = false;
    fc_launch(a->client, a->choice, confirm);
}

static void sample(App* a, bool confirmed) {
    const uint32_t frequency = 433920000;
    if(!furi_hal_region_is_frequency_allowed(frequency) ||
       !furi_hal_subghz_is_frequency_valid(frequency)) {
        message(a, "Region unavailable");
        return;
    }
    if(!confirmed && !fc_confirm(a->sd.dialogs, "Receive only",
                   a->playing ? "433.92 MHz RSSI\nSend one value to TV?"
                              : "433.92 MHz RSSI\nLocal display only?",
                   "Sample"))
        return;
    furi_hal_subghz_reset();
    furi_hal_subghz_load_custom_preset(subghz_device_cc1101_preset_ook_270khz_async_regs);
    furi_hal_subghz_set_frequency_and_path(frequency);
    furi_hal_subghz_rx();
    furi_delay_ms(12);
    int rssi = (int)furi_hal_subghz_get_rssi();
    furi_hal_subghz_idle();
    furi_hal_subghz_sleep();
    if(rssi < -140 || rssi > 0) {
        message(a, "No valid reading");
        return;
    }
    a->rssi[2] = a->rssi[1];
    a->rssi[1] = a->rssi[0];
    a->rssi[0] = rssi;
    a->sampled = furi_get_tick();
    a->readings++;
    if(a->playing) fc_sample(a->client, rssi);
    if(a->page == Remote) snprintf(a->last, sizeof a->last, "RSSI %d dBm", rssi);
}

static void pad_action(App* a, FcRequest action, bool from_tv) {
    if(action == PairPad &&
       fc_confirm(a->sd.dialogs, "Pair P2?", "Allow nearby pad\nfor 30 seconds", "Pair")) {
        a->pair = furi_get_tick();
        a->paired_window = true;
        fc_command(a->client, FcPair);
    } else if(action == ForgetPad &&
              fc_confirm(a->sd.dialogs, "Forget P2?", "Remove saved pad", "Forget")) {
        a->paired_window = false;
        fc_command(a->client, FcForget);
    } else if(action == CancelPair && (!from_tv || fc_confirm(a->sd.dialogs, "Cancel pairing?",
                                                              "Close P2 window", "Cancel"))) {
        a->paired_window = false;
        fc_command(a->client, FcCancel);
    }
}

static bool keypress(App* a, InputEvent e) {
    InputKey k = e.key;
    check_session(a);
    if(a->reviewed) {
        if(k == InputKeyBack) {
            a->reviewed = false;
            storage_file_close(a->sd.file);
        }
        return true;
    }
    if(a->page == Remote && connection(a) != OpenRemote) {
        a->request = None;
        a->page = Guide;
        return true;
    }
    // Keep polling UART during review. A blocking system dialog can outlive
    // both the TV request and the session in which it was authorized.
    if(a->page == Remote && a->reviewing_sample) {
        if(k == InputKeyBack || (k == InputKeyOk && e.type == InputTypeShort && a->sample_visible)) {
            a->reviewing_sample = a->sample_visible = false;
            a->request = None;
            if(k == InputKeyOk && !expired(a->requested, 15000)) sample(a, true);
        }
        return true;
    }
    if(a->page == Remote && a->sharing == Asking) {
        if(k == InputKeyBack) {
            answer_share(a, false);
            if(e.type == InputTypeShort) return true;
        } else if(k == InputKeyOk) {
            if(e.type == InputTypeLong && a->prompt_visible && !expired(a->asked, 30000))
                answer_share(a, true);
            return true;
        }
    }
    if(k == InputKeyOk && e.type == InputTypeLong) {
        if(a->page == Remote && a->playing && a->request && !expired(a->requested, 15000)) {
            FcRequest r = a->request;
            if(r == Sample) {
                a->reviewing_sample = true;
                return true;
            }
            a->request = None;
            if(r == Music)
                browse(a, FcMusic);
            else if(r == ChooseApp)
                browse(a, FcInstalled);
            else
                pad_action(a, r, true);
        }
        return true;
    }
    if(a->page == Remote && e.type != InputTypeLong) {
        static const FcKey keys[] = {
            [InputKeyUp] = FcUp,       [InputKeyDown] = FcDown, [InputKeyLeft] = FcLeft,
            [InputKeyRight] = FcRight, [InputKeyOk] = FcOk,     [InputKeyBack] = FcBack};
        if((unsigned)k < COUNT_OF(keys)) fc_input(a->client, keys[k]);
        return true;
    }
    if(k == InputKeyBack) {
        if(a->page == Home) return false;
        if(a->inbox.bytes) {
            inbox_finish(a, FcRejectedResult, "Download cancelled");
            return true;
        }
        if(a->page == PadTest) {
            a->page = Hub;
            return true;
        }
        if(a->page == Upload) finish(a, false, "Cancelled");
        if(a->page == Code) {
            memset(a->code, 0, sizeof a->code);
            memset(a->ticket, 0, sizeof a->ticket);
        }
        a->waiting = false;
        a->request = None;
        a->page = Home;
        return true;
    }
    switch(a->page) {
    case Inbox:
        if(a->offer_visible && !a->inbox.bytes && a->inbox.size) {
            if(k == InputKeyOk)
                inbox_start(a);
            else if(k == InputKeyLeft && e.type == InputTypeShort)
                inbox_finish(a, FcRejectedResult, "Offer rejected");
        }
        break;
    case Home:
        if(k == InputKeyDown) a->item = (a->item + 1) % ItemCount;
        if(k == InputKeyUp) a->item = (a->item + ItemCount - 1) % ItemCount;
        if(k == InputKeyOk) select_item(a);
        break;
    case Guide:
        if(k == InputKeyOk) {
            TvAction action = connection(a);
            if(action == OpenRemote) {
                a->page = Remote;
                COPY(a->last, "");
            } else if(action == CheckBoard || action == CheckWifi) {
                fc_command(a->client, FcStatus);
                a->last_query = furi_get_tick();
            } else {
                discover(a);
            }
        }
        break;
    case Reconnect:
        if(k == InputKeyOk) {
            if(connection(a) == OpenRemote)
                a->page = Guide;
            else if(a->retry_code && connection(a) == FindLocal)
                enter_code(a, a->local_host);
            else
                discover(a);
        }
        break;
    case Discover:
        // A session may have started while the picker was open.
        if(a->playing) {
            a->page = Guide;
            break;
        }
        if(!a->count && a->found && !a->waiting && k == InputKeyOk) discover(a);
        if(!a->count || a->waiting) break;
        if(k == InputKeyDown) a->choice = (a->choice + 1) % a->count;
        if(k == InputKeyUp) a->choice = (a->choice + a->count - 1) % a->count;
        if(k == InputKeyOk) {
            if(!strcmp(a->mode, "local")) {
                enter_code(a, a->tv[a->choice]);
            } else {
                launch(a, false);
            }
        }
        break;
    case Replace:
        if(k == InputKeyOk && !expired(a->replace, 5500)) launch(a, true);
        break;
    case Code:
        if(a->waiting) break;
        if(k == InputKeyRight) a->cursor = (a->cursor + 1) % 6;
        if(k == InputKeyLeft) a->cursor = (a->cursor + 5) % 6;
        if(k == InputKeyUp || k == InputKeyDown)
            a->code[a->cursor] = '0' + (a->code[a->cursor] - '0' + (k == InputKeyUp ? 1 : 9)) % 10;
        if(k == InputKeyOk) {
            if(fc_local_at(a->client, a->code, *a->local_host ? a->local_host : NULL)) {
                a->waiting = true;
                a->launched = furi_get_tick();
                memset(a->code, 0, sizeof a->code);
            } else {
                message(a, "Invalid pairing data");
            }
        }
        break;
    case Rssi:
        if(k == InputKeyOk) sample(a, false);
        break;
    case Hub:
        if(k == InputKeyOk)
            pad_action(a, PairPad, false);
        else if(k == InputKeyLeft)
            pad_action(a, CancelPair, false);
        else if(k == InputKeyRight && e.type == InputTypeShort)
            pad_action(a, ForgetPad, false);
        else if(k == InputKeyDown)
            a->page = PadTest;
        else if(k == InputKeyUp) {
            a->page = Remote;
            COPY(a->last, "P1 Flipper input");
        }
        break;
    case Survey:
        if(k == InputKeyOk) fc_command(a->client, FcScan);
        break;
    case Message:
    case Diagnostics:
        if(k == InputKeyOk) {
            a->page = Diagnostics;
            fc_command(a->client, FcStatus);
        }
        break;
    default:
        break;
    }
    return true;
}

static void tick(App* a) {
    if(a->inbox.size && expired(a->inbox.offered, 120000)) {
        if(a->inbox.bytes)
            inbox_finish(a, FcFailedResult, "Offer expired");
        else
            a->inbox = (FcInbox){0};
    }
    if(a->inbox.bytes && expired(a->inbox.requested, 10000))
        inbox_finish(a, FcFailedResult, "Download timed out");
    if(a->request && (a->page != Remote || expired(a->requested, 15000))) {
        a->request = None;
        a->reviewing_sample = a->sample_visible = false;
    }
    if(a->paired_window && expired(a->pair, 30000)) a->paired_window = false;
    check_session(a);
    if(a->sharing == Asking && (a->page != Remote || expired(a->asked, 30000)))
        answer_share(a, false);
    if(a->tx.size && expired(a->tx.since, a->tx.music ? 65000 : 12000))
        finish(a, false, "Transfer timed out");
    if(!status_current(a)) {
        a->pad.connected = false;
        a->wifi = false;
        COPY(a->cast, "offline");
        COPY(a->ble, "unknown");
    }
    TvAction action = connection(a);
    if((a->page == Remote && action != OpenRemote) ||
       (a->page == Reconnect && action == OpenRemote) ||
       ((a->page == Code || a->page == Discover || a->page == Replace || a->page == Reconnect) &&
        (action == CheckBoard || action == CheckWifi))) {
        a->waiting = false;
        a->request = None;
        memset(a->code, 0, sizeof a->code);
        memset(a->ticket, 0, sizeof a->ticket);
        a->page = Guide;
    }
    if(a->page == Code && a->waiting && expired(a->launched, *a->ticket ? 60000 : 20000))
        message(a, "Pairing timed out");
    if(a->page == Replace && expired(a->replace, 5500)) message(a, "Launch expired");
    if(a->page == Discover && !a->found && !a->waiting && expired(a->launched, 15000))
        message(a, "No discovery reply");
    if(a->page == Discover && a->waiting && expired(a->launched, 20000)) {
        a->waiting = false;
        message(a, "No launch reply");
    }
    if(expired(a->last_query, 4000)) {
        fc_command(a->client, FcStatus);
        a->last_query = furi_get_tick();
    }
}

int32_t flippercast_app(void* arg) {
    UNUSED(arg);
    App* a = calloc(1, sizeof *a);
    a->sd.dialogs = furi_record_open(RECORD_DIALOGS);
    a->client = fc_open();
    if(!a->client) {
        fc_confirm(a->sd.dialogs, "UART busy", "Close serial apps", "Close");
        furi_record_close(RECORD_DIALOGS);
        free(a);
        return 1;
    }
    COPY(a->mode, "unknown");
    COPY(a->cast, "offline");
    COPY(a->ble, "unknown");
    a->sd.mode = a->mode;
    a->sd.storage = furi_record_open(RECORD_STORAGE);
    a->sd.file = storage_file_alloc(a->sd.storage);
    a->keys = furi_message_queue_alloc(12, sizeof(InputEvent));
    a->lock = furi_mutex_alloc(FuriMutexTypeNormal);
    a->port = view_port_alloc();
    view_port_draw_callback_set(a->port, draw, a);
    view_port_input_callback_set(a->port, input, a);
    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, a->port, GuiLayerFullscreen);
    fc_command(a->client, FcStatus);
    a->last_query = furi_get_tick();
    redraw(a);
    uint32_t rendered = furi_get_tick();
    for(;;) {
        const FcJson* d;
        for(int i = 0; i < 8 && (d = fc_poll(a->client)); i++)
            event(a, d);
        InputEvent key;
        bool pressed =
            furi_message_queue_get(a->keys, &key,
                                   furi_ms_to_ticks((a->tx.size || a->inbox.bytes) ? 3 : 25)) ==
            FuriStatusOk;
        if(pressed && !keypress(a, key)) break;
        tick(a);
        if(pressed || expired(rendered, 150)) {
            redraw(a);
            rendered = furi_get_tick();
        }
    }
    view_port_enabled_set(a->port, false);
    gui_remove_view_port(gui, a->port);
    view_port_free(a->port);
    furi_record_close(RECORD_GUI);
    furi_mutex_free(a->lock);
    furi_message_queue_free(a->keys);
    end_session(a);
    storage_file_free(a->sd.file);
    furi_record_close(RECORD_STORAGE);
    if(a->paired_window) fc_command(a->client, FcCancel);
    fc_close(a->client);
    furi_record_close(RECORD_DIALOGS);
    free(a);
    return 0;
}
