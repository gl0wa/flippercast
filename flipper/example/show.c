#include "../client/flippercast.h"
#include <dialogs/dialogs.h>

// Independent example. No launcher, SD card, or shared process required.
int32_t show_on_tv_app(void* arg) {
    UNUSED(arg);
    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    DialogMessage* dialog = dialog_message_alloc();
    dialog_message_set_header(dialog, "Show on TV", 64, 3, AlignCenter, AlignTop);
    dialog_message_set_text(dialog, "Launch TV home?", 64, 25, AlignCenter, AlignTop);
    dialog_message_set_buttons(dialog, NULL, "Launch", NULL);
    if(dialog_message_show(dialogs, dialog) == DialogMessageButtonCenter) {
        FcClient* client = fc_open();
        const char* result = "UART busy";
        if(client) {
            fc_launch(client, -1, false);
            result = "No reply. Check board.";
            uint32_t start = furi_get_tick();
            while(furi_get_tick() - start < furi_ms_to_ticks(12000)) {
                const FcJson* event = fc_poll(client);
                if(!event) {
                    furi_delay_ms(20);
                    continue;
                }
                const FcNode* root = event->nodes + 1;
                const char* type = fc_str(fc_get(event, root, "type"));
                if(!strcmp(type, "error")) {
                    result = "Open FlipperCast\nto resolve TV setup.";
                    break;
                }
                if(!strcmp(type, "status") && fc_get(event, root, "playing")->kind == 't') {
                    result = "Connected to TV";
                    break;
                }
            }
            fc_close(client);
        }
        dialog_message_set_text(dialog, result, 64, 19, AlignCenter, AlignTop);
        dialog_message_set_buttons(dialog, NULL, "Done", NULL);
        dialog_message_show(dialogs, dialog);
    }
    dialog_message_free(dialog);
    furi_record_close(RECORD_DIALOGS);
    return 0;
}
