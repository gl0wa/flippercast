#include "../client/transfer.h"
#include "demo.h"
#include <dialogs/dialogs.h>

static bool read_demo(void* context, uint8_t* bytes, size_t length) {
    FcTransfer* tx = context;
    if(tx->sent + length > sizeof demo - 1) return false;
    memcpy(bytes, demo + tx->sent, length);
    return true;
}

static const char* show(FcClient* client) {
    SHA256_CTX ctx;
    char hash[65];
    sha256_init(&ctx);
    sha256_update(&ctx, (const uint8_t*)demo, sizeof demo - 1);
    fc_hash_finish(&ctx, hash);
    FcTransfer tx = {0};
    bool launching = false;
    fc_command(client, FcStatus);
    uint32_t start = furi_get_tick();
    while(furi_get_tick() - start < furi_ms_to_ticks(15000)) {
        const FcJson* event = fc_poll(client);
        if(!event) {
            furi_delay_ms(10);
            continue;
        }
        const FcNode* root = event->nodes + 1;
        const char* type = fc_str(fc_get(event, root, "type"));
        if(!strcmp(type, "error")) break;
        if(!strcmp(type, "status")) {
            if(strcmp(fc_str(fc_get(event, root, "mode")), "hybrid") ||
               fc_get(event, root, "wifi")->kind != 't')
                break;
            if(tx.size) {
                if(fc_get(event, root, "playing")->kind != 't') break;
                continue;
            }
            if(fc_get(event, root, "playing")->kind == 't') {
                if(!fc_start(&tx, client, furi_get_tick(), sizeof demo - 1, hash)) break;
            } else if(!launching) {
                // Never replace another session from this example.
                launching = fc_launch(client, -1, false);
            }
        } else if(tx.size && !strcmp(type, "ack")) {
            int64_t offset;
            if(!fc_number(fc_get(event, root, "offset"), &offset) ||
               !fc_ack(&tx, client, furi_get_tick(), offset, read_demo, &tx))
                break;
        } else if(fc_complete(&tx) && !strcmp(type, "done"))
            return "Sent. Check TV for\nreview or launch.";
    }
    if(tx.size) fc_command(client, FcAbort);
    return "No delivery. Check TV\nsetup in FlipperCast.";
}

// Independent example. No launcher, SD card, or shared process required.
int32_t show_on_tv_app(void* arg) {
    UNUSED(arg);
    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    DialogMessage* dialog = dialog_message_alloc();
    dialog_message_set_header(dialog, "Show on TV", 64, 3, AlignCenter, AlignTop);
    dialog_message_set_text(dialog, "Send Two Dice?\nNo permissions", 64, 19, AlignCenter,
                            AlignTop);
    dialog_message_set_buttons(dialog, NULL, "Send", NULL);
    if(dialog_message_show(dialogs, dialog) == DialogMessageButtonCenter) {
        FcClient* client = fc_open();
        const char* result = client ? show(client) : "UART busy";
        fc_close(client);
        dialog_message_set_text(dialog, result, 64, 19, AlignCenter, AlignTop);
        dialog_message_set_buttons(dialog, NULL, "Done", NULL);
        dialog_message_show(dialogs, dialog);
    }
    dialog_message_free(dialog);
    furi_record_close(RECORD_DIALOGS);
    return 0;
}
