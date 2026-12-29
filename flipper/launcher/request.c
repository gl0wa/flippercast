#include "request.h"
#include <string.h>

// Never turn untrusted TV requests into board commands, file paths or URLs.
FcRequest fc_request(const FcJson* d) {
    const FcNode* root = d->nodes + 1;
    if(strcmp(fc_str(fc_get(d, root, "type")), "request")) return None;
    const char* action = fc_str(fc_get(d, root, "action"));
    if(!strcmp(action, "scan") && !strcmp(fc_str(fc_get(d, root, "band")), "subghz")) return Sample;
    if(!strcmp(action, "player") && !strcmp(fc_str(fc_get(d, root, "command")), "list"))
        return Music;
    if(!strcmp(action, "package")) return ChooseApp;
    int64_t player;
    if(!fc_number(fc_get(d, root, "player"), &player) || player != 2) return None;
    if(!strcmp(action, "pair")) return PairPad;
    if(!strcmp(action, "forget")) return ForgetPad;
    if(!strcmp(action, "cancel")) return CancelPair;
    return None;
}
