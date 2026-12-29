// main/pp_audio.h
// Full-duplex audio pipeline for the recorder: a microphone task streams
// 20 ms frames to the gateway while a playback task drains downlink PCM to
// the speaker through a bounded ring buffer. Both tasks run outside LVGL and
// button callbacks; the state is changed only through the effects the session
// state machine requests.
#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Starts both worker tasks. The BSP codec must already be open at 16 kHz,
// 16-bit mono. Idempotent while the tasks exist.
esp_err_t pp_audio_start(void);
// Cooperative stop: cancels both workers and waits for them to acknowledge.
esp_err_t pp_audio_stop(void);

void pp_audio_set_mic(bool on);
// accept: downlink PCM is queued for the speaker; flush drops what is queued.
void pp_audio_set_accept(bool accept, bool flush);

// Downlink PCM from the gateway (called from the WebSocket task; bounded).
void pp_audio_receive(const uint8_t *pcm, size_t bytes);

// True when nothing is queued and the last written chunk has left I2S; the
// app uses this to report PP_SESSION_PLAYBACK_DRAINED once.
bool pp_audio_drained(void);
uint16_t pp_audio_level(void);     // microphone RMS of the latest frame, 0..32768
uint32_t pp_audio_dropped(void);   // downlink bytes refused by a full ring

#ifdef __cplusplus
}
#endif
