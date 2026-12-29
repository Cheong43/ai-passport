// main/pp_audio.c
#include "pp_audio.h"

#include "bsp_audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pp_gateway.h"
#include "pp_pcm.h"
#include <string.h>

static const char *TAG = "pp_audio";

#define PP_AUDIO_RING_FRAMES 20u
#define PP_AUDIO_PRIME_FRAMES 3u
#define PP_AUDIO_DRAIN_MS 120

// Protected by the port critical section: pushed from the WebSocket task,
// popped from the playback task.
static uint8_t s_ring_storage[PP_AUDIO_RING_FRAMES * PP_PCM_FRAME_BYTES];
static pp_pcm_ring_t s_ring;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_accept;
static bool s_primed;

static volatile bool s_mic_on;
static volatile uint16_t s_level;
static TaskHandle_t s_mic_task;
static TaskHandle_t s_play_task;
static SemaphoreHandle_t s_mic_stopped;
static SemaphoreHandle_t s_play_stopped;
static volatile bool s_cancel;
static int64_t s_last_write_us;

void pp_audio_set_mic(bool on) {
    s_mic_on = on;
    if (!on) s_level = 0;
}

void pp_audio_set_accept(bool accept, bool flush) {
    taskENTER_CRITICAL(&s_lock);
    if (flush) {
        pp_pcm_ring_flush(&s_ring);
        s_primed = false;
    }
    s_accept = accept;
    taskEXIT_CRITICAL(&s_lock);
}

void pp_audio_receive(const uint8_t *pcm, size_t bytes) {
    if (!pcm || bytes == 0) return;
    taskENTER_CRITICAL(&s_lock);
    if (s_accept) pp_pcm_ring_push(&s_ring, pcm, bytes);
    taskEXIT_CRITICAL(&s_lock);
}

bool pp_audio_drained(void) {
    bool empty;
    int64_t since_us;
    taskENTER_CRITICAL(&s_lock);
    empty = s_ring.size == 0;
    since_us = esp_timer_get_time() - s_last_write_us;
    taskEXIT_CRITICAL(&s_lock);
    return empty && since_us > (int64_t)PP_AUDIO_DRAIN_MS * 1000;
}

uint16_t pp_audio_level(void) {
    return s_level;
}

uint32_t pp_audio_dropped(void) {
    taskENTER_CRITICAL(&s_lock);
    const uint32_t dropped = s_ring.dropped;
    taskEXIT_CRITICAL(&s_lock);
    return dropped;
}

static void mic_task(void *arg) {
    (void)arg;
    static uint8_t frame[PP_PCM_FRAME_BYTES];
    for (;;) {
        if (s_cancel) break;
        if (bsp_audio_read(frame, sizeof(frame)) != ESP_OK) {
            ESP_LOGW(TAG, "Microphone read failed; retrying");
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        s_level = s_mic_on ? pp_pcm_rms(frame, sizeof(frame)) : 0;
        if (s_mic_on) {
            if (pp_gateway_send_pcm(frame, sizeof(frame)) != 0) {
                // Not connected or the queue is full: drop, never block.
                s_level = 0;
            }
        }
    }
    xSemaphoreGive(s_mic_stopped);
    for (;;) vTaskSuspend(NULL);
}

static void playback_task(void *arg) {
    (void)arg;
    static uint8_t frame[PP_PCM_FRAME_BYTES];
    for (;;) {
        if (s_cancel) break;
        size_t got = 0;
        bool want = false;
        taskENTER_CRITICAL(&s_lock);
        const size_t queued = s_ring.size;
        if (!s_primed && s_accept && queued >= PP_AUDIO_PRIME_FRAMES * PP_PCM_FRAME_BYTES) {
            s_primed = true;
        }
        if (queued >= sizeof(frame) && (!s_accept || s_primed)) {
            got = pp_pcm_ring_pop(&s_ring, frame, sizeof(frame));
        } else if (s_accept) {
            want = true;   // keep the codec clocked while waiting for PCM
        }
        if (queued < sizeof(frame)) s_primed = false;   // re-prime after an underrun
        taskEXIT_CRITICAL(&s_lock);

        bool wrote = false;
        if (got == sizeof(frame)) {
            wrote = bsp_audio_write(frame, got) == ESP_OK;
            if (!wrote) ESP_LOGW(TAG, "Speaker write failed");
        } else if (want) {
            memset(frame, 0, sizeof(frame));
            wrote = bsp_audio_write(frame, sizeof(frame)) == ESP_OK;
        }
        if (wrote) {
            taskENTER_CRITICAL(&s_lock);
            s_last_write_us = esp_timer_get_time();
            taskEXIT_CRITICAL(&s_lock);
        } else if (!want) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    xSemaphoreGive(s_play_stopped);
    for (;;) vTaskSuspend(NULL);
}

esp_err_t pp_audio_start(void) {
    if (s_mic_task && s_play_task) return ESP_OK;
    if (!s_ring.buffer) pp_pcm_ring_init(&s_ring, s_ring_storage, sizeof(s_ring_storage));
    s_mic_stopped = xSemaphoreCreateBinary();
    s_play_stopped = xSemaphoreCreateBinary();
    if (!s_mic_stopped || !s_play_stopped) return ESP_ERR_NO_MEM;
    s_cancel = false;
    s_mic_on = false;
    s_accept = false;
    s_primed = false;
    s_last_write_us = 0;
    if (!s_mic_task &&
        xTaskCreate(mic_task, "pp_mic", 4096, NULL, 5, &s_mic_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    if (!s_play_task &&
        xTaskCreate(playback_task, "pp_play", 4096, NULL, 5, &s_play_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t pp_audio_stop(void) {
    s_cancel = true;
    const TickType_t timeout = pdMS_TO_TICKS(2000);
    bool ok = true;
    if (s_mic_task && (!s_mic_stopped || xSemaphoreTake(s_mic_stopped, timeout) != pdTRUE)) {
        ok = false;
    }
    if (s_play_task && (!s_play_stopped || xSemaphoreTake(s_play_stopped, timeout) != pdTRUE)) {
        ok = false;
    }
    if (!ok) {
        ESP_LOGW(TAG, "Audio workers did not stop; retry");
        return ESP_ERR_TIMEOUT;
    }
    if (s_mic_task) {
        vTaskDelete(s_mic_task);
        s_mic_task = NULL;
    }
    if (s_play_task) {
        vTaskDelete(s_play_task);
        s_play_task = NULL;
    }
    if (s_mic_stopped) {
        vSemaphoreDelete(s_mic_stopped);
        s_mic_stopped = NULL;
    }
    if (s_play_stopped) {
        vSemaphoreDelete(s_play_stopped);
        s_play_stopped = NULL;
    }
    return ESP_OK;
}
