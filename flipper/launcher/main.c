#include "sd.h"
#include "request.h"
#include <subghz/devices/cc1101_configs.h>
#include <furi_hal.h>
#include "../client/transfer.h"
#include <core/memmgr_heap.h>
#include <gui/gui.h>
#include <input/input.h>
#include <stdio.h>
#include <string.h>

enum { MaxTvs = 8, RowWidth = 32 };
typedef enum {
    Home,
    Remote,
    Discover,
    Code,
    Replace,
    Hub,
    PadTest,
    Diagnostics,
    Survey,
    Rssi,
    Upload,
    Inbox,
    Message
} Page;
typedef enum {
    Control,
    Find,
    Local,
    Installed,
    Install,
    Audio,
    Controller,
    Wireless,
    Info,
    Stop,
    SubGhz,
    SwitchMode,
    Receive,
    ItemCount
} Item;
static const char* const items[ItemCount] = {
    "TV remote",       "Find Cast TVs", "Pair local TV",  "Installed apps",
    "Install from SD", "Stream MP3",    "Controller hub", "Wi-Fi survey",
    "Diagnostics",     "Stop session",  "Sub-GHz RSSI",   "Switch TV mode",
    "Receive from phone"};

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
    FcInbox inbox;
    bool offer_visible;
    Page page;
    unsigned item;
    char tv[MaxTvs][RowWidth];
    int choice, count;
    char code[7], ticket[7], local_host[16];
    unsigned cursor;
    char mode[12], cast[16], ble[16], last[RowWidth];
    bool wifi, playing, found, waiting;
    Pad pad;
    int aps, peak, channel;
    uint32_t last_rx, last_query, launched, replace, pair, signal;
    bool paired_window;
    FcRequest request;
    uint32_t requested;
    int rssi[3];
    unsigned readings;
    uint32_t sampled;
    unsigned events;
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

static void draw(Canvas* canvas, void* context) {
    App* a = context;
    furi_mutex_acquire(a->lock, FuriWaitForever);
    Screen s = a->screen;
    furi_mutex_release(a->lock);
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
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
    for(int i = 0; i < 4; i++) {
        int y = 15 + i * 12;
        if(s.selected == i) {
            canvas_draw_rbox(canvas, 0, y, 128, 12, 3);
            canvas_set_color(canvas, ColorWhite);
        }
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

#define ROW(n, ...) snprintf(s.row[n], RowWidth, __VA_ARGS__)

static void redraw(App* a) {
    Screen s = {.selected = -1, .online = a->events && !expired(a->last_rx, 10000)};
    a->offer_visible = a->page == Inbox && a->inbox.size && !a->inbox.bytes;
    const char* title = "FlipperCast";
    switch(a->page) {
    case Home: {
        if(a->inbox.size) title = "Phone offer";
        int start = a->item > 3 ? a->item - 3 : 0;
        s.selected = a->item - start;
        for(int i = 0; i < 4; i++) {
            const char* label = items[start + i];
            if(start + i == Find && !strcmp(a->mode, "local")) label = "Find local TVs";
            ROW(i, "%s", label);
        }
        break;
    }
    case Discover:
        title = a->waiting ? "Launching..." : !strcmp(a->mode, "local") ? "Local TVs" : "Cast TVs";
        if(!a->count) ROW(0, "%s", a->found ? "No TVs found" : "Searching...");
        for(int i = 0, start = a->choice > 3 ? a->choice - 3 : 0; i < 4 && start + i < a->count;
            i++) {
            ROW(i, "%s", a->tv[start + i]);
            if(start + i == a->choice) s.selected = i;
        }
        break;
    case Remote:
        title = "TV remote";
        ROW(0, "%s / %s", a->mode, a->playing ? "active" : a->cast);
        if(a->request) {
            static const char* const descriptions[] = {
                "",           "Pair P2",      "Forget P2", "Cancel pairing", "Sub-GHz sample",
                "Choose MP3", "Choose SD app"};
            ROW(1, "TV: %s", descriptions[a->request]);
            ROW(2, "Hold OK to review");
        } else {
            ROW(1, "D-pad + OK + Back");
            ROW(2, "%s", a->last);
        }
        ROW(3, "Hold Back for menu");
        break;
    case Code:
        title = *a->local_host ? a->local_host : "Local TV code";
        if(*a->ticket) {
            ROW(0, "Match ticket on TV");
            ROW(1, "%s", a->ticket);
            ROW(2, "Confirm on TV");
        } else {
            ROW(0, "Up/down to change");
            for(unsigned i = 0; i < 6; i++)
                snprintf(&s.row[1][i * 3], 4, i == a->cursor ? "[%c]" : " %c ", a->code[i]);
            ROW(2, "Left/right to move");
            ROW(3, "OK to pair");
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
        ROW(3, "Right forget  Up test");
        break;
    case PadTest:
        title = "P2 / ESP BLE";
        s.diagram = a->pad.connected && s.online;
        s.pad = a->pad;
        if(!s.diagram) ROW(1, "P2 disconnected");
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
        ROW(1, "%s / Wi-Fi %s", a->mode, a->wifi ? "on" : "off");
        ROW(2, "TV %.10s BLE %.8s", a->cast, a->ble);
        ROW(3, "%lu KB free / OK poll", (unsigned long)memmgr_get_free_heap() / 1024);
        break;
    case Inbox:
        title = "Receive from phone";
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
        title = a->tx.music ? "MP3 to TV" : "Sending app";
        if(a->tx.size < 1024)
            ROW(0, "%lu / %lu bytes", (unsigned long)a->tx.sent, (unsigned long)a->tx.size);
        else
            ROW(0, "%lu / %lu KB", (unsigned long)a->tx.sent / 1024,
                (unsigned long)a->tx.size / 1024);
        ROW(1, a->tx.seekable ? "%lu%% file position" : "%lu%% sent",
            (unsigned long)(((uint64_t)a->tx.sent * 100) / a->tx.size));
        ROW(2, "%s",
            a->tx.ending  ? "Finishing..."
            : a->tx.music ? "OK play / pause"
                          : "Waiting for ACK");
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
    a->page = Message;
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

static void finish(App* a, bool success, const char* text) {
    if(!success) fc_command(a->client, FcAbort);
    storage_file_close(a->sd.file);
    message(a, text);
    if(success) a->page = Remote;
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

static void event(App* a, const FcJson* d) {
    const FcNode* root = d->nodes + 1;
    const char* type = TEXT("type");
    a->events++;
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
        if(a->page == Upload) finish(a, false, "Bridge restarting");
        else message(a, "Bridge restarting");
        return;
    }
    if(TYPE("status")) {
        a->wifi = VALUE("wifi")->kind == 't';
        a->playing = VALUE("playing")->kind == 't';
        COPY(a->cast, TEXT("cast"));
        COPY(a->ble, TEXT("ble"));
        if(*TEXT("mode")) COPY(a->mode, TEXT("mode"));
        if(!a->playing || strcmp(a->mode, "local")) {
            if(a->inbox.bytes)
                inbox_finish(a, FcFailedResult, "TV disconnected");
            else
                a->inbox = (FcInbox){0};
        }
        if(!a->wifi) {
            a->count = 0;
            a->choice = 0;
        }
        if(!a->playing) {
            a->request = None;
            if(a->page == Upload && a->tx.seekable) finish(a, false, "TV disconnected");
        }
        if(a->playing && ((a->page == Code && *a->ticket) || (a->page == Discover && a->waiting))) {
            a->page = Remote;
            a->waiting = false;
            memset(a->ticket, 0, sizeof a->ticket);
            COPY(a->last, "Session active");
        }
    } else if(TYPE("state") && a->page == Remote) {
        int focus = number(VALUE("focus"), 0, 9999, -1);
        if(focus >= 0) snprintf(a->last, sizeof a->last, "%.13s #%d", TEXT("screen"), focus + 1);
    } else if(TYPE("request") && a->page == Remote && a->playing) {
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
    else if(TYPE("pending") && a->page == Code && strlen(TEXT("ticket")) == 6) {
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
        if(a->inbox.bytes)
            inbox_finish(a, FcFailedResult, code);
        else if(a->page == Upload)
            finish(a, false, code);
        else if(a->page == Discover && a->waiting && !strcmp(code, "replace")) {
            a->page = Replace;
            a->replace = furi_get_tick();
        } else
            message(a, !strcmp(code, "no_ble") ? "No BLE on this board" : code);
        a->waiting = false;
        a->paired_window = false;
    } else if(a->page == Upload) {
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
    if(!fc_browse(&a->sd, action)) return;
    if(a->sd.music) fc_command(a->client, FcTracks);
    bool started = a->sd.music ?
                       fc_start_audio(&a->tx, a->client, furi_get_tick(), a->sd.size) :
                       fc_start(&a->tx, a->client, furi_get_tick(), a->sd.size, a->sd.package.sha);
    if(started)
        a->page = Upload;
    else
        finish(a, false, "Cannot start");
}

static void select_item(App* a) {
    switch(a->item) {
    case Control:
        a->page = Remote;
        COPY(a->last, "");
        break;
    case Find:
        a->page = Discover;
        a->choice = a->count = 0;
        a->found = false;
        a->launched = furi_get_tick();
        a->waiting = false;
        fc_command(a->client, FcDiscover);
        break;
    case SwitchMode: {
        bool local = !strcmp(a->mode, "hybrid");
        if(!a->wifi || a->playing || (!local && strcmp(a->mode, "local"))) {
            message(a, "Need idle Wi-Fi");
        } else if(fc_confirm(a->sd.dialogs, local ? "Use local TV?" : "Use hybrid Cast?",
                             local ? "LAN only. Restart" : "Google + Pages. Reboot", "Switch")) {
            fc_change_mode(a->client, local);
        }
        break;
    }
    case Local:
        a->local_host[0] = 0;
        a->cursor = 0;
        a->page = Code;
        COPY(a->code, "000000");
        memset(a->ticket, 0, sizeof a->ticket);
        break;
    case Installed:
        browse(a, FcInstalled);
        break;
    case Install:
        browse(a, FcInstall);
        break;
    case Audio:
        browse(a, FcMusic);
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
        if(fc_confirm(a->sd.dialogs, "Stop TV?", "End owned session", "Stop"))
            fc_command(a->client, FcStop);
        break;
    }
}

static void launch(App* a, bool confirm) {
    a->waiting = true;
    a->launched = furi_get_tick();
    a->page = Discover;
    fc_launch(a->client, a->choice, confirm);
}

static void sample(App* a) {
    const uint32_t frequency = 433920000;
    if(!furi_hal_region_is_frequency_allowed(frequency) ||
       !furi_hal_subghz_is_frequency_valid(frequency)) {
        message(a, "Region unavailable");
        return;
    }
    if(!fc_confirm(a->sd.dialogs, "Receive only",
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
    if(k == InputKeyOk && e.type == InputTypeLong) {
        if(a->page == Remote && a->playing && a->request && !expired(a->requested, 15000)) {
            FcRequest r = a->request;
            a->request = None;
            if(r == Sample)
                sample(a);
            else if(r == Music)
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
    if(a->page == Upload && a->tx.music && k == InputKeyOk) {
        fc_input(a->client, FcPlayPause);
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
    case Discover:
        if(!a->count || a->waiting) break;
        if(k == InputKeyDown) a->choice = (a->choice + 1) % a->count;
        if(k == InputKeyUp) a->choice = (a->choice + a->count - 1) % a->count;
        if(k == InputKeyOk) {
            if(!strcmp(a->mode, "local")) {
                if(strlen(a->tv[a->choice]) >= sizeof a->local_host) break;
                strcpy(a->local_host, a->tv[a->choice]);
                a->cursor = 0;
                a->page = Code;
                COPY(a->code, "000000");
                memset(a->ticket, 0, sizeof a->ticket);
            } else {
                launch(a, false);
            }
        }
        break;
    case Replace:
        if(k == InputKeyOk && !expired(a->replace, 5500)) launch(a, true);
        break;
    case Code:
        if(*a->ticket) break;
        if(k == InputKeyRight) a->cursor = (a->cursor + 1) % 6;
        if(k == InputKeyLeft) a->cursor = (a->cursor + 5) % 6;
        if(k == InputKeyUp || k == InputKeyDown)
            a->code[a->cursor] = '0' + (a->code[a->cursor] - '0' + (k == InputKeyUp ? 1 : 9)) % 10;
        if(k == InputKeyOk &&
           !fc_local_at(a->client, a->code, *a->local_host ? a->local_host : NULL))
            message(a, "Invalid pairing data");
        break;
    case Rssi:
        if(k == InputKeyOk) sample(a);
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
    if(a->inbox.bytes) {
        if(expired(a->inbox.requested, 10000))
            inbox_finish(a, FcFailedResult, "Download timed out");
        return;
    }
    if(a->request && (a->page != Remote || expired(a->requested, 15000))) a->request = None;
    if(a->paired_window && expired(a->pair, 30000)) a->paired_window = false;
    if(a->page == Upload) {
        if(expired(a->tx.since, a->tx.music ? 65000 : 12000))
            finish(a, false, "Transfer timed out");
        return;
    }
    if(a->events && expired(a->last_rx, 10000)) {
        a->inbox = (FcInbox){0};
        a->pad.connected = false;
        a->playing = false;
        a->wifi = false;
        a->request = None;
        COPY(a->cast, "offline");
        COPY(a->ble, "unknown");
    }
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
            furi_message_queue_get(
                a->keys, &key, furi_ms_to_ticks((a->page == Upload || a->inbox.bytes) ? 3 : 25)) ==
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
    storage_file_free(a->sd.file);
    furi_record_close(RECORD_STORAGE);
    if(a->paired_window) fc_command(a->client, FcCancel);
    fc_close(a->client);
    furi_record_close(RECORD_DIALOGS);
    free(a);
    return 0;
}
