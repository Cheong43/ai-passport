// tests/test_pp_session.c — replays gateway event sequences through the
// recorder session state machine without a radio or audio hardware.
#include "pp_session.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        ++failures; \
        printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

static unsigned feed(pp_session_t *s, pp_session_event_t ev, const char *action, bool ok) {
    pp_session_handle(s, ev, action, ok);
    return s->effects;
}

static unsigned event(pp_session_t *s, const char *action, bool ok) {
    return feed(s, PP_SESSION_GATEWAY_EVENT, action, ok);
}

int main(void) {
    pp_session_t s;
    unsigned fx;

    // Idle: OK opens the socket but no PCM may flow before media.configured.
    pp_session_init(&s);
    CHECK(s.state == PP_SESSION_OFFLINE && !s.mic_enabled);
    fx = feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    CHECK(s.state == PP_SESSION_CONNECTING);
    CHECK((fx & PP_EFFECT_RETRY_CONNECT) && !(fx & PP_EFFECT_MIC_ON));
    fx = feed(&s, PP_SESSION_TRANSPORT_CONNECTED, NULL, true);
    CHECK(s.state == PP_SESSION_HANDSHAKE && !(fx & PP_EFFECT_MIC_ON));
    fx = event(&s, "session.updated", true);
    CHECK(s.state == PP_SESSION_HANDSHAKE && fx == 0);
    fx = event(&s, "media.configured", true);
    CHECK(s.state == PP_SESSION_LISTENING);
    CHECK((fx & PP_EFFECT_MIC_ON) && !(fx & PP_EFFECT_MIC_OFF));

    // A full turn: speech -> thinking -> speaking -> drained -> listening.
    fx = event(&s, "input.speech.started", true);
    CHECK(s.state == PP_SESSION_LISTENING && fx == 0);
    fx = event(&s, "response.created", true);
    CHECK(s.state == PP_SESSION_THINKING);
    CHECK(s.mic_enabled && s.accept_audio == false);
    fx = event(&s, "response.audio.started", true);
    CHECK(s.state == PP_SESSION_SPEAKING && s.accept_audio);
    CHECK(fx & PP_EFFECT_FLUSH_PLAYBACK);
    fx = event(&s, "response.audio.done", true);
    CHECK(s.state == PP_SESSION_SPEAKING && !s.accept_audio && fx == 0);
    fx = event(&s, "response.ended", true);
    CHECK(s.state == PP_SESSION_SPEAKING);
    fx = feed(&s, PP_SESSION_PLAYBACK_DRAINED, NULL, true);
    CHECK(s.state == PP_SESSION_LISTENING && s.mic_enabled && fx == 0);

    // Muting while listening pauses at Ready; muting during speech keeps the
    // state Speaking until the speaker drains, then lands on Ready.
    fx = feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    CHECK(!s.mic_enabled && (fx & PP_EFFECT_MIC_OFF) && s.state == PP_SESSION_READY);
    fx = feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    CHECK(s.mic_enabled && (fx & PP_EFFECT_MIC_ON) && s.state == PP_SESSION_LISTENING);
    fx = event(&s, "response.audio.started", true);
    CHECK(s.state == PP_SESSION_SPEAKING);
    fx = feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    CHECK(!s.mic_enabled && (fx & PP_EFFECT_MIC_OFF) && s.state == PP_SESSION_SPEAKING);
    fx = feed(&s, PP_SESSION_PLAYBACK_DRAINED, NULL, true);
    CHECK(s.state == PP_SESSION_READY && !s.mic_enabled);

    // Interruption flushes the speaker and returns to the resting state.
    fx = event(&s, "response.audio.started", true);
    CHECK(s.accept_audio);
    fx = event(&s, "response.interrupted", true);
    CHECK(!s.accept_audio && (fx & PP_EFFECT_FLUSH_PLAYBACK) && s.state == PP_SESSION_READY);

    // Ending: session.close first, disconnect when the gateway confirms.
    fx = feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    CHECK(s.state == PP_SESSION_LISTENING);
    fx = feed(&s, PP_SESSION_USER_END, NULL, true);
    CHECK((fx & (PP_EFFECT_MIC_OFF | PP_EFFECT_FLUSH_PLAYBACK | PP_EFFECT_SEND_CLOSE)));
    CHECK(!(fx & PP_EFFECT_DISCONNECT) && s.end_requested && s.state == PP_SESSION_READY);
    fx = event(&s, "session.closing", true);
    CHECK(s.state == PP_SESSION_READY);
    fx = event(&s, "session.closed", true);
    CHECK(s.state == PP_SESSION_OFFLINE && (fx & PP_EFFECT_DISCONNECT) && !s.end_requested);

    // Errors anywhere stop the mic, flush playback and wait for the user.
    pp_session_init(&s);
    feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    feed(&s, PP_SESSION_TRANSPORT_CONNECTED, NULL, true);
    event(&s, "media.configured", true);
    CHECK(s.state == PP_SESSION_LISTENING && s.mic_enabled);
    fx = event(&s, "media.configured", false);
    CHECK(s.state == PP_SESSION_ERROR && !s.mic_enabled && !s.accept_audio);
    CHECK((fx & PP_EFFECT_MIC_OFF) && (fx & PP_EFFECT_FLUSH_PLAYBACK));
    fx = event(&s, "error", true);
    CHECK(s.state == PP_SESSION_ERROR && !(fx & PP_EFFECT_MIC_OFF));
    fx = feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    CHECK(s.state == PP_SESSION_CONNECTING && (fx & PP_EFFECT_RETRY_CONNECT));

    // A transport drop mid-session returns to Offline without a retry.
    feed(&s, PP_SESSION_TRANSPORT_CONNECTED, NULL, true);
    event(&s, "media.configured", true);
    event(&s, "response.audio.started", true);
    fx = feed(&s, PP_SESSION_TRANSPORT_DISCONNECTED, NULL, true);
    CHECK(s.state == PP_SESSION_OFFLINE && !s.mic_enabled && !s.accept_audio);
    CHECK((fx & PP_EFFECT_MIC_OFF) && (fx & PP_EFFECT_FLUSH_PLAYBACK));
    CHECK(!(fx & PP_EFFECT_DISCONNECT) && !(fx & PP_EFFECT_RETRY_CONNECT));

    // A gateway-initiated close is surfaced as an error, not a clean end.
    pp_session_init(&s);
    feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    feed(&s, PP_SESSION_TRANSPORT_CONNECTED, NULL, true);
    fx = event(&s, "session.closed", true);
    CHECK(s.state == PP_SESSION_ERROR && (fx & PP_EFFECT_DISCONNECT));

    // Ending while still connecting just cancels the connection attempt.
    pp_session_init(&s);
    feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    fx = feed(&s, PP_SESSION_USER_END, NULL, true);
    CHECK(s.state == PP_SESSION_OFFLINE && (fx & PP_EFFECT_DISCONNECT));
    fx = feed(&s, PP_SESSION_USER_END, NULL, true);
    CHECK(s.state == PP_SESSION_OFFLINE && fx == 0);

    // Cancelling the mic request before media.configured keeps it off.
    pp_session_init(&s);
    feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    feed(&s, PP_SESSION_TRANSPORT_CONNECTED, NULL, true);
    feed(&s, PP_SESSION_USER_TOGGLE_MIC, NULL, true);
    fx = event(&s, "media.configured", true);
    CHECK(s.state == PP_SESSION_READY && !s.mic_enabled && !(fx & PP_EFFECT_MIC_ON));

    // Display names cover every state.
    for (int st = 0; st <= (int)PP_SESSION_ERROR; ++st) {
        CHECK(pp_session_state_name((pp_session_state_t)st) != NULL);
    }

    if (failures) {
        printf("test_pp_session: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_session: PASS\n");
    return 0;
}
