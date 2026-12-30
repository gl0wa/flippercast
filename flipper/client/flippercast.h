#pragma once
#include "json.h"

#define FC_CHUNK 300
#define FC_FRAME 513

typedef struct FcClient FcClient;
typedef enum {
    FcStatus,
    FcDiscover,
    FcScan,
    FcPair,
    FcCancel,
    FcForget,
    FcStop,
    FcAbort,
    FcTracks
} FcCommand;
typedef enum {
    FcUp,
    FcDown,
    FcLeft,
    FcRight,
    FcOk,
    FcBack,
    FcPlay,
    FcPause,
    FcPlayPause,
    FcNext,
    FcPrevious
} FcKey;

// Single-owner USART client. Poll from the owning thread, never the ISR.
// The returned event borrows client storage until the next poll.
FcClient* fc_open(void);
void fc_close(FcClient* client);
const FcJson* fc_poll(FcClient* client);
uint32_t fc_dropped(FcClient* client);

bool fc_command(FcClient* client, FcCommand command);
bool fc_input(FcClient* client, FcKey key);
bool fc_launch(FcClient* client, int index, bool confirm); // -1 for automatic
bool fc_local(FcClient* client, const char* code);
bool fc_local_at(FcClient* client, const char* code, const char* host);
// Call only after explicit on-device approval. The bridge restarts on success.
bool fc_change_mode(FcClient* client, bool local);
bool fc_begin(FcClient* client, uint32_t size, const char* package_sha256); // NULL for MP3
bool fc_chunk(FcClient* client, uint32_t offset, const uint8_t* bytes, size_t count);
bool fc_end(FcClient* client, const char* mp3_sha256); // NULL for package
bool fc_sample(FcClient* client, int rssi);            // approved 433.92 MHz RSSI in dBm

typedef enum { FcInstalledResult, FcRejectedResult, FcFailedResult } FcSdResult;
bool fc_sd_get(FcClient* client, const char* sha256, uint32_t offset);
bool fc_sd_result(FcClient* client, const char* sha256, FcSdResult result);
