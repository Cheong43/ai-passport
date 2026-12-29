// main/pp_session.c
#include "pp_session.h"

#include <string.h>

void pp_session_init(pp_session_t *session) {
    if (!session) return;
    memset(session, 0, sizeof(*session));
    session->state = PP_SESSION_OFFLINE;
}

const char *pp_session_state_name(pp_session_state_t state) {
    switch (state) {
    case PP_SESSION_OFFLINE: return "Offline";
    case PP_SESSION_CONNECTING: return "Connecting";
    case PP_SESSION_HANDSHAKE: return "Negotiating";
    case PP_SESSION_READY: return "Ready";
    case PP_SESSION_LISTENING: return "Listening";
    case PP_SESSION_THINKING: return "Thinking";
    case PP_SESSION_SPEAKING: return "Speaking";
    case PP_SESSION_ERROR: return "Error";
    default: return "Unknown";
    }
}

// The microphone streams only while the gateway accepts media, so the user's
// intent (mic_wanted) and the effective streaming state (mic_enabled) differ
// between "press OK" and "media.configured".
static void set_mic(pp_session_t *s, bool on) {
    if (on == s->mic_enabled) return;
    s->mic_enabled = on;
    s->effects |= on ? PP_EFFECT_MIC_ON : PP_EFFECT_MIC_OFF;
}

static void apply_mic_intent(pp_session_t *s) {
    set_mic(s, s->mic_wanted);
}

static void stop_everything(pp_session_t *s, bool disconnect) {
    s->mic_wanted = false;
    set_mic(s, false);
    s->accept_audio = false;
    s->effects |= PP_EFFECT_FLUSH_PLAYBACK;
    if (disconnect) s->effects |= PP_EFFECT_DISCONNECT;
    s->end_requested = false;
}

static void go_home(pp_session_t *s) {
    s->state = s->mic_enabled ? PP_SESSION_LISTENING : PP_SESSION_READY;
}

pp_session_state_t pp_session_handle(pp_session_t *s, pp_session_event_t event,
                                     const char *action, bool success) {
    if (!s) return PP_SESSION_OFFLINE;
    s->effects = 0;

    switch (event) {
    case PP_SESSION_TRANSPORT_CONNECTED:
        s->accept_audio = false;
        s->end_requested = false;
        s->state = PP_SESSION_HANDSHAKE;
        break;

    case PP_SESSION_TRANSPORT_DISCONNECTED:
        stop_everything(s, false);
        s->state = PP_SESSION_OFFLINE;
        break;

    case PP_SESSION_PLAYBACK_DRAINED:
        if (s->state == PP_SESSION_SPEAKING) {
            s->accept_audio = false;
            go_home(s);
        }
        break;

    case PP_SESSION_USER_TOGGLE_MIC:
        switch (s->state) {
        case PP_SESSION_OFFLINE:
        case PP_SESSION_ERROR:
            // Open the socket first; the microphone follows media.configured.
            s->mic_wanted = true;
            s->end_requested = false;
            s->effects |= PP_EFFECT_RETRY_CONNECT;
            s->state = PP_SESSION_CONNECTING;
            break;
        case PP_SESSION_CONNECTING:
        case PP_SESSION_HANDSHAKE:
            s->mic_wanted = !s->mic_wanted;
            break;
        case PP_SESSION_READY:
            s->mic_wanted = true;
            apply_mic_intent(s);
            s->state = PP_SESSION_LISTENING;
            break;
        case PP_SESSION_LISTENING:
            s->mic_wanted = false;
            apply_mic_intent(s);
            s->state = PP_SESSION_READY;
            break;
        case PP_SESSION_THINKING:
            s->mic_wanted = !s->mic_wanted;
            apply_mic_intent(s);
            if (s->mic_wanted) s->state = PP_SESSION_LISTENING;
            break;
        case PP_SESSION_SPEAKING:
            // Full duplex: the microphone may be muted while the reply plays;
            // the state stays Speaking until the speaker drains.
            s->mic_wanted = !s->mic_wanted;
            apply_mic_intent(s);
            break;
        }
        break;

    case PP_SESSION_USER_END:
        if (s->state == PP_SESSION_OFFLINE) break;
        if (s->state == PP_SESSION_CONNECTING) {
            stop_everything(s, true);
            s->state = PP_SESSION_OFFLINE;
            break;
        }
        // Tell the gateway first so its single upstream session is released
        // promptly; the owner times out and disconnects if it never answers.
        s->mic_wanted = false;
        set_mic(s, false);
        s->accept_audio = false;
        s->effects |= PP_EFFECT_FLUSH_PLAYBACK | PP_EFFECT_SEND_CLOSE;
        s->end_requested = true;
        s->state = PP_SESSION_READY;
        break;

    case PP_SESSION_GATEWAY_EVENT: {
        if (!action) break;
        if (!success || strcmp(action, "error") == 0) {
            stop_everything(s, false);
            s->state = PP_SESSION_ERROR;
            break;
        }
        if (strcmp(action, "media.configured") == 0) {
            s->state = PP_SESSION_READY;
            apply_mic_intent(s);
            if (s->mic_enabled) s->state = PP_SESSION_LISTENING;
            break;
        }
        if (strcmp(action, "input.speech.started") == 0) {
            if (s->state == PP_SESSION_READY || s->state == PP_SESSION_THINKING) {
                s->state = PP_SESSION_LISTENING;
            }
            break;
        }
        if (strcmp(action, "response.created") == 0) {
            if (s->state == PP_SESSION_LISTENING) s->state = PP_SESSION_THINKING;
            break;
        }
        if (strcmp(action, "response.audio.started") == 0) {
            s->effects |= PP_EFFECT_FLUSH_PLAYBACK;
            s->accept_audio = true;
            s->state = PP_SESSION_SPEAKING;
            break;
        }
        if (strcmp(action, "response.audio.done") == 0 ||
            strcmp(action, "response.ended") == 0) {
            // End of network delivery is not end of audible playback; the
            // speaker reports PP_SESSION_PLAYBACK_DRAINED separately.
            s->accept_audio = false;
            break;
        }
        if (strcmp(action, "response.audio.stop") == 0 ||
            strcmp(action, "response.interrupted") == 0) {
            s->accept_audio = false;
            s->effects |= PP_EFFECT_FLUSH_PLAYBACK;
            go_home(s);
            break;
        }
        if (strcmp(action, "session.closing") == 0) {
            s->mic_wanted = false;
            set_mic(s, false);
            s->accept_audio = false;
            s->effects |= PP_EFFECT_FLUSH_PLAYBACK;
            s->state = PP_SESSION_READY;
            break;
        }
        if (strcmp(action, "session.closed") == 0) {
            const bool by_user = s->end_requested;
            stop_everything(s, true);
            // A close we did not ask for is a failure worth showing; the user
            // decides whether to reconnect.
            s->state = by_user ? PP_SESSION_OFFLINE : PP_SESSION_ERROR;
            break;
        }
        // session.updated, task.completed, diagnostics and unknown actions
        // do not move the state.
        break;
    }
    }
    return s->state;
}
