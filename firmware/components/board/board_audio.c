// Speaker output: ES8311 codec + NS4150B amp (PA on GPIO46) through the BSP's
// esp_codec_dev handle. Notes are synthesized (sine with a bell-like decay); the codec
// and amp are opened per pattern and closed afterwards to save power.

#include <math.h>
#include <string.h>

#include "board.h"
#include "bsp/esp-bsp.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "audio";

#define SAMPLE_RATE 16000
#define CHUNK 256
#define MAX_NOTES 32

static esp_codec_dev_handle_t s_spk;
static TaskHandle_t s_task;
static SemaphoreHandle_t s_lock;

static board_note_t s_notes[MAX_NOTES];
static size_t s_count;
static int s_volume;
static volatile uint32_t s_generation;  // bumped by play/stop; playback aborts on change
static volatile bool s_busy;

static bool synth_note(const board_note_t *n, uint32_t gen)
{
    static int16_t buf[CHUNK];
    const int total = (int)((uint32_t)n->dur_ms * SAMPLE_RATE / 1000);
    const int attack = SAMPLE_RATE / 200;   // 5 ms
    const int release = SAMPLE_RATE / 100;  // 10 ms, avoids clicks
    const float tau = (float)total / 3.0f;
    const float w = 2.0f * (float)M_PI * (float)n->freq_hz / SAMPLE_RATE;
    float phase = 0;

    for (int i = 0; i < total;) {
        if (s_generation != gen) return false;
        const int len = total - i < CHUNK ? total - i : CHUNK;
        for (int k = 0; k < len; k++, i++) {
            float a = 0;
            if (n->freq_hz) {
                a = expf(-(float)i / tau);
                if (i < attack) a *= (float)i / attack;
                if (total - i < release) a *= (float)(total - i) / release;
                // Fundamental plus a quiet octave partial: rounder than a bare sine.
                a *= 0.8f * sinf(phase) + 0.2f * sinf(2.0f * phase);
                phase += w;
                if (phase > 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
            }
            buf[k] = (int16_t)(a * 30000.0f);
        }
        esp_codec_dev_write(s_spk, buf, len * (int)sizeof(int16_t));
    }
    return true;
}

static void audio_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        board_note_t notes[MAX_NOTES];
        size_t count;
        int volume;
        uint32_t gen;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        memcpy(notes, s_notes, sizeof notes);
        count = s_count;
        volume = s_volume;
        gen = s_generation;
        xSemaphoreGive(s_lock);
        if (count == 0) continue;

        s_busy = true;
        esp_codec_dev_sample_info_t fs = {
            .bits_per_sample = 16,
            .channel = 1,
            .sample_rate = SAMPLE_RATE,
        };
        if (esp_codec_dev_open(s_spk, &fs) == ESP_CODEC_DEV_OK) {
            esp_codec_dev_set_out_vol(s_spk, volume);
            for (size_t i = 0; i < count; i++) {
                if (!synth_note(&notes[i], gen)) break;
            }
            esp_codec_dev_close(s_spk);
        } else {
            ESP_LOGE(TAG, "codec open failed");
        }
        s_busy = false;
    }
}

esp_err_t board_audio_init(void)
{
    s_spk = bsp_audio_codec_speaker_init();
    ESP_RETURN_ON_FALSE(s_spk, ESP_FAIL, TAG, "speaker codec init failed");
    // Idle I2S channels must be off, or they block light sleep (vendored BSP patch).
    bsp_audio_channels_disable();
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");
    BaseType_t ok = xTaskCreatePinnedToCore(audio_task, "audio", 4096, NULL, 6, &s_task, 1);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "ES8311 speaker ready");
    return ESP_OK;
}

void board_audio_play(const board_note_t *notes, size_t count, int volume)
{
    if (!s_task) return;
    if (count > MAX_NOTES) count = MAX_NOTES;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_notes, notes, count * sizeof(*notes));
    s_count = count;
    s_volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    s_generation++;
    xSemaphoreGive(s_lock);
    xTaskNotifyGive(s_task);
}

void board_audio_stop(void)
{
    s_generation++;
}

bool board_audio_busy(void)
{
    return s_busy;
}
