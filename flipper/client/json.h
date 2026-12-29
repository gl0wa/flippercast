#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Tiny in-place tree for the UART and SDK subset. Strings borrow the buffer.
// Each node's next index skips its entire subtree. Node 0 means missing.
typedef struct {
    char* text;
    uint8_t next;
    char kind;
} FcNode;

typedef struct {
    FcNode nodes[128];
    uint8_t used;
} FcJson;

bool fc_parse(FcJson* doc, char* bytes, size_t length);
const FcNode* fc_get(const FcJson* doc, const FcNode* object, const char* key);
const char* fc_str(const FcNode* node);
bool fc_number(const FcNode* node, int64_t* value);
#define FC_EACH(doc, child, parent)                                                                \
    for(const FcNode* child = (parent) + 1; child < (doc)->nodes + (parent)->next;                 \
        child = (doc)->nodes + child->next)
