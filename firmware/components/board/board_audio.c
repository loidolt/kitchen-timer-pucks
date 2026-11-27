// Speaker output: ES8311 codec + NS4150B amp (PA on GPIO46) through the BSP's
// esp_codec_dev handle. Notes are synthesized by the shared bell synth (kt/chime.h); the
// codec and amp are opened per pattern and closed afterwards to save power.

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

// Render the pattern with the shared bell synth (core/src/chime.c) in small chunks, so
// a new play() or stop() cuts in within ~16 ms.
static void play_pattern(const board_note_t *notes, size_t count, uint32_t gen)
{
    static kt_synth_t synth;
    static int16_t buf[CHUNK];
    kt_synth_start(&synth, notes, count, SAMPLE_RATE, 100);  // loudness: codec volume
    size_t got;
    while (s_generation == gen && (got = kt_synth_render(&synth, buf, CHUNK)) > 0) {
        esp_codec_dev_write(s_spk, buf, (int)(got * sizeof(int16_t)));
    }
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
            play_pattern(notes, count, gen);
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
