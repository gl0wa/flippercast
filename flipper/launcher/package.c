#include "package.h"
#include <stdio.h>
#include <string.h>

#define GET(obj, key) fc_get(d, obj, key)
#define STR(obj, key) fc_str(GET(obj, key))
#define IS(obj, key, val) (!strcmp(STR(obj, key), val))
#define LOWER "abcdefghijklmnopqrstuvwxyz"
#define DIGITS "0123456789"
#define ALNUM LOWER "ABCDEFGHIJKLMNOPQRSTUVWXYZ" DIGITS

static bool fields(const FcJson* d, const FcNode* n, size_t count) {
    if(n->kind != '{') return false;
    size_t seen = 0;
    for(const FcNode* k = n + 1; k < d->nodes + n->next; k = d->nodes + (k + 1)->next)
        ++seen;
    return seen == count;
}

static bool id(const char* s) {
    if(strlen(s) > 64 || !strchr(s, '.')) return false;
    for(;;) {
        if(*s < 'a' || *s > 'z') return false;
        s += strspn(s, LOWER DIGITS "-");
        if(!*s) return true;
        if(*s++ != '.') return false;
    }
}

static bool version(const char* s) {
    for(unsigned i = 0; i < 3; i++) {
        size_t n = strspn(s, DIGITS);
        if(!n || n > 5 || (n > 1 && *s == '0')) return false;
        s += n;
        if(i == 2) return *s == 0;
        if(*s++ != '.') return false;
    }
    return false;
}

static bool source(const char* s) {
    if(strncmp(s, "https://", 8) || strlen(s) > 200) return false;
    s += 8;
    unsigned parts = 0;
    while(1) {
        size_t n = strspn(s, ALNUM "-");
        if(!n) return false;
        parts++;
        s += n;
        if(*s != '.') break;
        s++;
    }
    return parts >= 2 && *s++ == '/' && *s && *s != '.' && *s != '/' && !s[strspn(s, ALNUM "._/-")];
}

static bool label(const char* s, size_t max) {
    if(!*s || *s == ' ' || strlen(s) > max) return false;
    // Material shown in trust prompts must be printable on the Flipper.
    for(; *s; s++)
        if((unsigned char)*s < 32 || (unsigned char)*s > 126) return false;
    return true;
}

static bool schema(const FcJson* d, const FcNode* n, size_t required) {
    if(!IS(n, "schemaVersion", "1.0.0")) return false;
    const FcNode* ext = GET(n, "extensions");
    if(!ext->kind) return fields(d, n, required);
    if(ext->kind != '{' || !fields(d, n, required + 1)) return false;
    size_t count = 0;
    for(const FcNode* k = ext + 1; k < d->nodes + ext->next; k = d->nodes + (k + 1)->next) {
        if(++count > 8 || !id(k->text) || !label(fc_str(k + 1), 128)) return false;
    }
    return true;
}

static bool range(const FcNode* n, int low, int high) {
    int64_t value;
    return fc_number(n, &value) && value >= low && value <= high;
}

static bool list(const FcJson* d, const FcNode* arr, const char* a, const char* b) {
    if(arr->kind != '[') return false;
    unsigned mask = 0;
    FC_EACH(d, v, arr) {
        if(a && !strcmp(fc_str(v), a) && !(mask & 1))
            mask |= 1;
        else if(b && !strcmp(fc_str(v), b) && !(mask & 2))
            mask |= 2;
        else
            return false;
    }
    return mask == ((a ? 1u : 0u) | (b ? 2u : 0u));
}

static bool workshop_activity(const char* activity) {
    static const char* const activities[] = {
        "resistor", "led",     "bits",  "uart",  "relay",   "cargo", "orbit", "duel",
        "morse",    "antenna", "logic", "pixel", "display", "focus", "score", "lapse",
    };
    for(size_t i = 0; i < sizeof activities / sizeof activities[0]; i++)
        if(!strcmp(activity, activities[i])) return true;
    return false;
}

static bool view(const FcJson* d, const FcNode* n, const FcNode* m, FcPackage* pkg) {
    const char* a = NULL;
    const char* b = NULL;
    const char* api = "^1.0.0";
    const FcNode* modes = GET(m, "modes");
    bool both = list(d, modes, "local", "hybrid");
    if(IS(n, "type", "workshop")) {
        // Workshop requires both modes in this order. Legacy mode lists are unordered.
        if(!fields(d, n, 2) || !workshop_activity(STR(n, "activity")) || !both ||
           strcmp(fc_str(modes + 1), "local"))
            return false;
        api = "^1.1.0";
    } else if(IS(n, "type", "action")) {
        const FcNode* roll = GET(n, "action");
        if(!fields(d, n, 3) || !label(STR(n, "label"), 32) || !fields(d, roll, 3) ||
           !IS(roll, "type", "roll") || !range(GET(roll, "count"), 1, 8) ||
           !range(GET(roll, "sides"), 2, 100))
            return false;
    } else if(IS(n, "type", "signal") && fields(d, n, 2)) {
        const FcNode* bands = GET(n, "bands");
        if(list(d, bands, "wifi", NULL))
            a = "signal.wifi";
        else if(list(d, bands, "subghz", NULL))
            a = "signal.subghz";
        else if(list(d, bands, "wifi", "subghz")) {
            a = "signal.wifi";
            b = "signal.subghz";
        } else
            return false;
    } else if(IS(n, "type", "player") && fields(d, n, 1))
        a = "player.sd";
    else if(IS(n, "type", "controller") && fields(d, n, 2) && range(GET(n, "players"), 1, 4))
        a = "controller.input";
    else
        return false;
    if(!IS(m, "runtime", api) || !IS(m, "sdk", api) || !list(d, GET(m, "permissions"), a, b))
        return false;
    pkg->local = both || list(d, modes, "local", NULL);
    pkg->hybrid = both || list(d, modes, "hybrid", NULL);
    if(!pkg->local && !pkg->hybrid) return false;
    snprintf(pkg->permissions, sizeof pkg->permissions, "%s%s%s", a ? a : "No permissions",
             b ? "\n" : "", b ? b : "");
    return true;
}

bool fc_package(const FcJson* d, FcPackage* pkg) {
    const FcNode* root = d->nodes + 1;
    const FcNode* m = GET(root, "manifest");
    const FcNode* art = GET(m, "artwork");
    const char* glyph = STR(art, "glyph");
    const char* color = STR(art, "color");
    const char* license = STR(m, "license");
    if(!schema(d, root, 3) || !schema(d, m, 16) || !id(STR(m, "id")) ||
       !version(STR(m, "version")) || !source(STR(m, "source")) || !label(STR(m, "name"), 64) ||
       !label(STR(m, "author"), 80) || !label(STR(m, "description"), 280) || !label(license, 64) ||
       !strchr(ALNUM, *license) || license[strspn(license, ALNUM ".+-")] ||
       !(IS(m, "category", "games") || IS(m, "category", "media") ||
         IS(m, "category", "education") || IS(m, "category", "tools")) ||
       !fields(d, art, 2) || !label(glyph, 4) ||
       glyph[strspn(glyph, "ABCDEFGHIJKLMNOPQRSTUVWXYZ" DIGITS)] || *color != '#' ||
       strspn(color + 1, DIGITS "ABCDEFabcdef") != 6 || color[7] || !IS(m, "entry", "main") ||
       !list(d, GET(m, "boards"), "any", NULL) || !view(d, GET(root, "main"), m, pkg))
        return false;
    strcpy(pkg->id, STR(m, "id"));
    strcpy(pkg->version, STR(m, "version"));
    strcpy(pkg->source, STR(m, "source"));
    strcpy(pkg->name, STR(m, "name"));
    snprintf(pkg->filename, sizeof pkg->filename, "%s@%s@%s.fcp.json", pkg->id, pkg->version,
             pkg->sha);
    return true;
}

const char* fc_release_path(const FcJson* d) {
    const char* path = STR(d->nodes + 1, "path");
    size_t n = strlen(path);
    if(n <= 9 || n > 96 || strcmp(path + n - 9, ".fcp.json") || !strchr(LOWER DIGITS, *path) ||
       path[strspn(path, LOWER DIGITS "_.-")] || strstr(path, ".."))
        return NULL;
    return path;
}

// Manifest objects can be reordered, arrays must match in order. The validated
// manifest contains only objects, arrays and strings.
static bool equal(const FcJson* a, const FcNode* x, const FcJson* b, const FcNode* y) {
    if(x->kind != y->kind || x->next - (x - a->nodes) != y->next - (y - b->nodes)) return false;
    if(x->kind == '"') return !strcmp(x->text, y->text);
    if(x->kind == '{') {
        for(const FcNode* k = x + 1; k < a->nodes + x->next; k = a->nodes + (k + 1)->next)
            if(!equal(a, k + 1, b, fc_get(b, y, k->text))) return false;
        return true;
    }
    if(x->kind != '[') return false;
    const FcNode* v = y + 1;
    FC_EACH(a, u, x) {
        if(v >= b->nodes + y->next || !equal(a, u, b, v)) return false;
        v = b->nodes + v->next;
    }
    return v == b->nodes + y->next;
}

bool fc_release(const FcJson* d, const FcJson* package, const char* hash, size_t size) {
    const FcNode* root = d->nodes + 1;
    return size > 0 && size <= FC_PACKAGE_MAX && schema(d, root, 5) && fc_release_path(d) &&
           range(GET(root, "size"), size, size) && IS(root, "sha256", hash) &&
           equal(d, GET(root, "manifest"), package,
                 fc_get(package, package->nodes + 1, "manifest"));
}
