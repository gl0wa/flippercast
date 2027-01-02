#pragma once
typedef void DialogsApp;
typedef void DialogMessage;
#define dialog_message_alloc() NULL
#define dialog_message_set_header(dialog, title, x, y, h, v) ((void)(dialog))
#define dialog_message_set_text(dialog, text, x, y, h, v) ((void)(text))
#define dialog_message_set_buttons(dialog, left, center, right) ((void)(dialog))
static inline int dialog_message_show(DialogsApp* app, DialogMessage* dialog) {
    (void)app;
    (void)dialog;
    return 0;
}
#define dialog_message_free(dialog) ((void)(dialog))
#define DialogMessageButtonCenter 1
