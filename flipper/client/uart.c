#include "wire.h"
#include <expansion/expansion.h>
#include <furi_hal.h>

struct FcClient {
    Expansion* expansion;
    FuriHalSerialHandle* serial;
    FuriStreamBuffer* stream;
    FcReceiver rx;
    volatile uint32_t overruns;
    uint32_t seen;
    bool syncing;
};

static void receive_irq(FuriHalSerialHandle* serial, FuriHalSerialRxEvent event, void* context) {
    FcClient* c = context;
    if(event & FuriHalSerialRxEventData) {
        uint8_t byte = furi_hal_serial_async_rx(serial);
        if(!furi_stream_buffer_send(c->stream, &byte, 1, 0)) c->overruns++;
    }
    if(event & ~(FuriHalSerialRxEventIdle | FuriHalSerialRxEventData)) c->overruns++;
}

FcClient* fc_open(void) {
    FcClient* c = calloc(1, sizeof *c);
    c->expansion = furi_record_open(RECORD_EXPANSION);
    expansion_disable(c->expansion);
    c->serial = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    if(!c->serial) {
        fc_close(c);
        return NULL;
    }
    c->stream = furi_stream_buffer_alloc(2048, 1);
    furi_hal_serial_init(c->serial, 115200);
    // Expansion detection can leave a partial line on a live bridge.
    // End it before the first command so the status request is independent.
    furi_hal_serial_async_rx_start(c->serial, receive_irq, c, true);
    c->syncing = true;
    fc_write(c, "\n", 1);
    return c;
}

void fc_close(FcClient* c) {
    if(!c) return;
    if(c->serial) {
        furi_hal_serial_async_rx_stop(c->serial);
        furi_hal_serial_tx_wait_complete(c->serial);
        furi_hal_serial_deinit(c->serial);
        furi_hal_serial_control_release(c->serial);
        furi_stream_buffer_free(c->stream);
    }
    expansion_enable(c->expansion);
    furi_record_close(RECORD_EXPANSION);
    free(c);
}

const FcJson* fc_poll(FcClient* c) {
    uint8_t b;
    for(size_t i = 0; i < 2048 && furi_stream_buffer_receive(c->stream, &b, 1, 0); i++) {
        if(c->seen != c->overruns) {
            c->seen = c->overruns;
            // A missing byte can splice two valid lines. Drain pending bytes.
            size_t pending = furi_stream_buffer_bytes_available(c->stream);
            while(pending-- && furi_stream_buffer_receive(c->stream, &b, 1, 0)) {
            }
            c->rx.discard = true;
            continue;
        }
        if(!fc_receive(&c->rx, b)) continue;
        const FcJson* doc = &c->rx.event;
        if(c->syncing) {
            const FcNode* root = doc->nodes + 1;
            const char* type = fc_str(fc_get(doc, root, "type"));
            // State polls may arrive before the first status. Suppress only
            // the framing error produced by ending the expansion probe.
            if(!strcmp(type, "error") && !strcmp(fc_str(fc_get(doc, root, "code")), "frame")) {
                c->syncing = false;
                continue;
            }
            if(!strcmp(type, "status")) c->syncing = false;
        }
        return doc;
    }
    return NULL;
}

uint32_t fc_dropped(FcClient* c) {
    return c->rx.dropped + c->overruns;
}

bool fc_write(FcClient* c, const char* line, size_t size) {
    if(!c) return false;
    furi_hal_serial_tx(c->serial, (const uint8_t*)line, size);
    return true;
}
