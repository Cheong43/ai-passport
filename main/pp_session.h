// main/pp_session.h
// Recorder session state machine for the local AI gateway (/passport WebSocket).
// Pure C so the host tests can replay gateway event sequences without a radio.
//
// Protocol summary (see the gateway's passport-protocol.js):
//   * The device opens ws://<host>/passport?token=...; the gateway negotiates
//     media with the upstream model and pushes `session.updated` followed by
//     `media.configured`.
//   * The gateway only accepts binary PCM after a successful media.configured
//     and closes the session otherwise, so PCM frames are gated on the
//     accept_audio flag derived here.
//   * The device toggles the microphone with `mic_state` and ends the session
//     with `session.close`. Downlink binary PCM is a continuous S16LE stream.
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PP_SESSION_OFFLINE = 0,   // no socket; nothing to send
    PP_SESSION_CONNECTING,    // socket opening
    PP_SESSION_HANDSHAKE,     // socket open, waiting for media.configured
    PP_SESSION_READY,         // media configured, microphone off
    PP_SESSION_LISTENING,     // microphone streaming
    PP_SESSION_THINKING,      // model working on what it heard
    PP_SESSION_SPEAKING,      // downlink audio accepted, playback active
    PP_SESSION_ERROR,         // gateway or transport failure; user may retry
} pp_session_state_t;

typedef enum {
    PP_SESSION_TRANSPORT_CONNECTED = 1,
    PP_SESSION_TRANSPORT_DISCONNECTED,
    PP_SESSION_GATEWAY_EVENT,      // action + success describe a JSON event
    PP_SESSION_PLAYBACK_DRAINED,   // local speaker finished the last sample
    PP_SESSION_USER_TOGGLE_MIC,    // OK click
    PP_SESSION_USER_END,           // OK long press
} pp_session_event_t;

// Side effects the state machine asks the owner to perform. The owner applies
// them in order; MIC_OFF always precedes FLUSH so stale audio cannot leak.
typedef enum {
    PP_EFFECT_MIC_ON         = 1u << 0,   // start streaming 20 ms PCM frames
    PP_EFFECT_MIC_OFF        = 1u << 1,   // stop streaming; send mic_state=false
    PP_EFFECT_FLUSH_PLAYBACK = 1u << 2,   // drop queued downlink audio
    PP_EFFECT_SEND_CLOSE     = 1u << 3,   // send {"action":"session.close"}
    PP_EFFECT_DISCONNECT     = 1u << 4,   // tear the socket down
    PP_EFFECT_RETRY_CONNECT  = 1u << 5,   // open the socket again
} pp_session_effect_t;

typedef struct {
    pp_session_state_t state;
    bool mic_wanted;       // user intent: the microphone should be live
    bool mic_enabled;      // effective: 20 ms PCM frames are being streamed
    bool accept_audio;     // downlink PCM between response.audio.started and done
    bool end_requested;    // session.close sent; waiting for the gateway to finish
    unsigned effects;      // OR of pp_session_effect_t from the last handle() call
} pp_session_t;

void pp_session_init(pp_session_t *session);
const char *pp_session_state_name(pp_session_state_t state);

// Feeds one event; session->effects holds the requested side effects and is
// cleared on entry. `action` is only read for PP_SESSION_GATEWAY_EVENT.
pp_session_state_t pp_session_handle(pp_session_t *session, pp_session_event_t event,
                                     const char *action, bool success);

#ifdef __cplusplus
}
#endif
