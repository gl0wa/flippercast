#include "sd.h"
#include <core/memmgr_heap.h>
#include <string.h>

#define ROOT "/ext/apps_data/flippercast"
#define LIBRARY ROOT "/installed"
#define STAGE ROOT "/install.tmp"

static DialogMessageButton prompt(DialogsApp* dialogs, const char* title, const char* text,
                                  const char* left, const char* ok) {
    DialogMessage* m = dialog_message_alloc();
    dialog_message_set_header(m, title, 64, 1, AlignCenter, AlignTop);
    dialog_message_set_text(m, text, 64, 14, AlignCenter, AlignTop);
    dialog_message_set_buttons(m, left, ok, NULL);
    DialogMessageButton result = dialog_message_show(dialogs, m);
    dialog_message_free(m);
    return result;
}

bool fc_confirm(DialogsApp* dialogs, const char* title, const char* text, const char* action) {
    return prompt(dialogs, title, text, NULL, action) == DialogMessageButtonCenter;
}

static bool fail(FcSD* sd, const char* text) {
    fc_confirm(sd->dialogs, "FlipperCast", text, "Close");
    return false;
}

static bool review(FcSD* sd, const char* title, const char* text) {
    // Limit line length even for all-wide uppercase URLs.
    while(*text) {
        char page[46];
        size_t used = 0;
        for(int i = 0; i < 3 && *text; i++) {
            if(i) page[used++] = '\n';
            for(int j = 0; j < 14 && *text; j++)
                page[used++] = *text++;
        }
        page[used] = 0;
        if(!fc_confirm(sd->dialogs, title, page, "Next")) return false;
    }
    return true;
}

static bool read_json(File* file, FcJson* doc, char** data, char* hash) {
    uint64_t size = storage_file_size(file);
    if(!size || size > FC_PACKAGE_MAX || size + 512 > memmgr_heap_get_max_free_block() ||
       size + 6000 > memmgr_get_free_heap())
        return false;
    *data = malloc(size + 1);
    if(storage_file_read(file, *data, size) != size) return false;
    (*data)[size] = 0;
    if(hash) {
        SHA256_CTX ctx;
        sha256_init(&ctx);
        sha256_update(&ctx, (uint8_t*)*data, size);
        fc_hash_finish(&ctx, hash);
    }
    return fc_parse(doc, *data, size);
}

static bool open_read(File* file, const char* path) {
    return storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING);
}

// A release may point only to a sibling basename. The native picker supplies
// the trusted directory. No path, script or network address from a package runs.
static bool inspect(FcSD* sd, FuriString* path, bool install, bool* released) {
    FcJson* pkg = malloc(sizeof *pkg);
    FcJson* rel = NULL;
    char *bytes = NULL, *metadata = NULL;
    bool valid = false;
    if(!read_json(sd->file, pkg, &bytes, sd->package.sha)) goto cleanup;
    const char* filename = fc_release_path(pkg);
    if(install && filename) {
        metadata = bytes;
        bytes = NULL;
        rel = pkg;
        pkg = malloc(sizeof *pkg);
        const char* s = furi_string_get_cstr(path);
        furi_string_left(path, strrchr(s, '/') + 1 - s);
        furi_string_cat_str(path, filename);
        storage_file_close(sd->file);
        if(!open_read(sd->file, furi_string_get_cstr(path)) ||
           !read_json(sd->file, pkg, &bytes, sd->package.sha))
            goto cleanup;
        *released = true;
    }
    sd->size = storage_file_size(sd->file);
    valid = fc_package(pkg, &sd->package) &&
            (!rel || fc_release(rel, pkg, sd->package.sha, sd->size)) &&
            storage_file_seek(sd->file, 0, true);
cleanup:
    free(bytes);
    free(metadata);
    free(pkg);
    free(rel);
    return valid;
}

static bool install_file(FcSD* sd, const char* dest) {
    if(storage_common_exists(sd->storage, dest)) return fail(sd, "Already installed");
    File* out = storage_file_alloc(sd->storage);
    bool ok = storage_file_open(out, STAGE, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    uint8_t bytes[512];
    uint32_t remaining = sd->size;
    SHA256_CTX ctx;
    sha256_init(&ctx);
    while(ok && remaining) {
        size_t n = MIN(remaining, sizeof bytes);
        ok = storage_file_read(sd->file, bytes, n) == n && storage_file_write(out, bytes, n) == n;
        if(ok) sha256_update(&ctx, bytes, n);
        remaining -= n;
    }
    char hash[65];
    fc_hash_finish(&ctx, hash);
    ok = ok && !strcmp(hash, sd->package.sha) && storage_file_sync(out);
    bool closed = storage_file_close(out);
    storage_file_free(out);
    if(!ok || !closed || storage_common_rename(sd->storage, STAGE, dest) != FSE_OK) {
        storage_common_remove(sd->storage, STAGE);
        return fail(sd, "Copy failed\nCheck SD space");
    }
    fc_confirm(sd->dialogs, "Installed", "Open Installed apps\nto send this version.", "Done");
    return false;
}

static bool select_package(FcSD* sd, FuriString* path, bool install) {
    bool released = false;
    if(!inspect(sd, path, install, &released))
        return fail(sd, "Invalid or unsupported\nv1 file, low RAM or\nchecksum mismatch");
    FcPackage* p = &sd->package;
    char dest[sizeof LIBRARY + FC_FILE_NAME + 2];
    snprintf(dest, sizeof dest, LIBRARY "/%s", p->filename);
    if(!install && strcmp(furi_string_get_cstr(path), dest))
        return fail(sd, "File name or hash\nmismatch. Reinstall.");
    if(!install) {
        DialogMessageButton choice =
            prompt(sd->dialogs, "Installed app", p->name, "Remove", "Review");
        if(choice == DialogMessageButtonLeft) {
            storage_file_close(sd->file);
            if(fc_confirm(sd->dialogs, "Remove file?", p->version, "Remove") &&
               storage_common_remove(sd->storage, dest) != FSE_OK)
                fail(sd, "Cannot remove file");
            return false;
        }
        if(choice != DialogMessageButtonCenter) return false;
        if((!p->local && !strcmp(sd->mode, "local")) || (!p->hybrid && !strcmp(sd->mode, "hybrid")))
            return fail(sd, "Incompatible TV mode");
    } else if(!fc_confirm(sd->dialogs, released ? "Release verified" : "Raw sideload",
                          released ? "Checksum matches.\nTrust the source?"
                                   : "No release checksum.\nTrust this SD file?",
                          "Review"))
        return false;
    if(!review(sd, "Application", p->name) || !review(sd, "App ID", p->id) ||
       !review(sd, "Claimed source", p->source) || !review(sd, "Version", p->version) ||
       !fc_confirm(sd->dialogs, "Permissions", p->permissions, install ? "Install" : "Send"))
        return false;
    return install ? install_file(sd, dest) : true;
}

bool fc_browse(FcSD* sd, FcBrowse action) {
    sd->music = action == FcMusic;
    const char* base = action == FcInstalled ? LIBRARY : "/ext";
    if(!sd->music &&
       (!storage_simply_mkdir(sd->storage, "/ext/apps_data") ||
        !storage_simply_mkdir(sd->storage, ROOT) || !storage_simply_mkdir(sd->storage, LIBRARY)))
        return fail(sd, "Cannot open library");
    FuriString* path = furi_string_alloc_set(base);
    DialogsFileBrowserOptions options;
    dialog_file_browser_set_basic_options(&options, sd->music ? ".mp3" : ".json", NULL);
    options.base_path = base;
    options.hide_ext = false;
    bool ready = false;
    if(dialog_file_browser_show(sd->dialogs, path, path, &options)) {
        const char* name = furi_string_get_cstr(path);
        if(!open_read(sd->file, name))
            fail(sd, "SD read failed");
        else if(sd->music) {
            uint64_t size = storage_file_size(sd->file);
            if(!size || size > 256UL * 1024 * 1024)
                fail(sd, "Invalid file size");
            else {
                sd->size = size;
                ready = fc_confirm(sd->dialogs, "Stream to LAN?",
                                   "Selected audio only\nTry 16-24 kbit/s\nExperimental", "Send");
            }
        } else
            ready = select_package(sd, path, action == FcInstall);
        if(!ready && storage_file_is_open(sd->file)) storage_file_close(sd->file);
    }
    furi_string_free(path);
    return ready;
}
