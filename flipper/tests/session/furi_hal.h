#pragma once
#include <stdlib.h>
#include <stdint.h>
typedef void FuriMessageQueue;
typedef void FuriMutex;
uint32_t furi_get_tick(void);

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#define UNUSED(x) ((void)(x))
#define furi_ms_to_ticks(ms) (ms)
#define furi_delay_ms(ms) ((void)0)
#define furi_record_open(record) NULL
#define furi_record_close(record) ((void)0)
#define furi_mutex_alloc(type) NULL
#define furi_mutex_acquire(lock, timeout) ((void)0)
#define furi_mutex_release(lock) ((void)0)
#define furi_mutex_free(lock) ((void)0)
#define furi_message_queue_alloc(n, size) NULL
#define furi_message_queue_get(queue, key, timeout) ((void)(queue), *(key) = (InputEvent){0}, 1)
#define furi_message_queue_put(queue, key, timeout) ((void)(queue))
#define furi_message_queue_free(queue) ((void)0)
#define FuriStatusOk 0
