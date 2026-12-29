#include "json.h"
#include <string.h>

static void space(char** p) {
    while(**p && strchr(" \t\r\n", **p))
        ++*p;
}

// Validate raw UTF-8. Reject overlong forms, surrogates, invalid continuations.
static bool utf8(char** p) {
    uint8_t a = *(*p)++;
    if(a < 0x80) return a >= 0x20;
    if(a < 0xc2 || a > 0xf4) return false;
    uint8_t b = **p;
    if((a == 0xe0 && b < 0xa0) || (a == 0xed && b >= 0xa0) || (a == 0xf0 && b < 0x90) ||
       (a == 0xf4 && b >= 0x90))
        return false;
    for(int n = a < 0xe0 ? 1 : a < 0xf0 ? 2 : 3; n; n--)
        if((*(*p)++ & 0xc0) != 0x80) return false;
    return true;
}

static bool string(char** p) {
    char* out = *p;
    while(**p != '"') {
        if(**p == '\\') {
            ++*p;
            // Deliberately narrow wire profile. Use literal UTF-8 for Unicode.
            if(!**p || !strchr("\\\"/", **p)) return false;
        }
        char* start = *p;
        if(!utf8(p)) return false;
        while(start < *p)
            *out++ = *start++;
    }
    ++*p;
    *out = 0;
    return true;
}

static bool digit(char c) {
    return c >= '0' && c <= '9';
}

static bool parse(FcJson* d, char** p, unsigned depth) {
    if(depth > 6 || d->used >= 128) return false;
    FcNode* n = &d->nodes[d->used++];
    n->text = *p;
    n->kind = **p;
    if(n->kind == '"') {
        n->text = ++*p;
        if(!string(p)) return false;
    } else if(n->kind == '{' || n->kind == '[') {
        bool object = n->kind == '{';
        char end = object ? '}' : ']';
        ++*p;
        space(p);
        if(**p != end) {
            for(;;) {
                if(object) {
                    n->next = d->used;
                    if(**p != '"' || !parse(d, p, depth + 1)) return false;
                    if(fc_get(d, n, d->nodes[n->next].text)->kind) return false;
                    space(p);
                    if(*(*p)++ != ':') return false;
                    space(p);
                }
                if(!parse(d, p, depth + 1)) return false;
                space(p);
                if(**p == end) break;
                if(*(*p)++ != ',') return false;
                space(p);
            }
        }
        ++*p;
    } else if(n->kind == '-' || digit(n->kind)) {
        n->kind = 'i';
        if(**p == '-') ++*p;
        if(!digit(**p) || (**p == '0' && digit((*p)[1]))) return false;
        while(digit(**p))
            ++*p;
        if(*p - n->text > 10) return false;
    } else if(!strncmp(*p, "true", 4) || !strncmp(*p, "null", 4)) {
        *p += 4;
    } else if(!strncmp(*p, "false", 5)) {
        *p += 5;
    } else
        return false;
    n->next = d->used;
    return true;
}

bool fc_parse(FcJson* d, char* bytes, size_t length) {
    if(bytes[length] || memchr(bytes, 0, length)) return false;
    d->nodes[0] = (FcNode){0};
    d->used = 1;
    space(&bytes);
    if(!parse(d, &bytes, 0)) return false;
    space(&bytes);
    return !*bytes && d->nodes[1].kind == '{';
}

const FcNode* fc_get(const FcJson* d, const FcNode* n, const char* key) {
    if(n->kind == '{') {
        for(const FcNode* k = n + 1; k < d->nodes + n->next; k = d->nodes + (k + 1)->next)
            if(!strcmp(k->text, key)) return k + 1;
    }
    return d->nodes;
}

const char* fc_str(const FcNode* n) {
    return n->kind == '"' ? n->text : "";
}

bool fc_number(const FcNode* n, int64_t* value) {
    if(n->kind != 'i') return false;
    const char* p = n->text;
    bool neg = *p == '-';
    if(neg) p++;
    int64_t x = 0;
    while(digit(*p))
        x = x * 10 + (*p++ - '0');
    *value = neg ? -x : x;
    return true;
}
