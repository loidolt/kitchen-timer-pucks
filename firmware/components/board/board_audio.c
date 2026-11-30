// Speaker output: ES8311 codec + NS4150B amp (PA on GPIO46) through the BSP's
// esp_codec_dev handle. Notes are synthesized by the shared bell synth (kt/chime.h); the
// codec and amp are opened for a pattern and closed HOLD_OPEN_MS after the last one.

#include <stdatomic.h>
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
// The codec's output level stays fixed and the synth scales the samples, exactly as the
// simulator does. esp_codec_dev's own volume is linear in dB (0 = -50 dB, 100 = 0 dB), so
// passing the app's 0..100 through it made "35" about 25 dB quieter than in the simulator.
// Lower this if the speaker distorts at full scale (README "Snd" checklist).
#define CODEC_OUT_VOL 100

static esp_codec_dev_handle_t s_spk;
static TaskHandle_t s_task;
static SemaphoreHandle_t s_lock;

static board_note_t s_notes[MAX_NOTES];
static size_t s_count;
static int s_volume;
static _Atomic uint32_t s_generation;  // bumped by play/stop; playback aborts on change

// Render the pattern with the shared bell synth (core/src/chime.c) in small chunks, so
// a new play() or stop() cuts in within ~16 ms.
static void play_pattern(const board_note_t *notes, size_t count, int volume, uint32_t gen)
{
    static kt_synth_t synth;
    static int16_t buf[CHUNK];
    kt_synth_start(&synth, notes, count, SAMPLE_RATE, volume);
    size_t got;
    while (s_generation == gen && (got = kt_synth_render(&synth, buf, CHUNK)) > 0) {
        esp_codec_dev_write(s_spk, buf, (int)(got * sizeof(int16_t)));
    }
}

// The codec and amp stay open this long after the last sound. Opening them takes long
// enough to swallow a 10 ms detent click and pops the amp, so a run of clicks or cues
// plays through one open; the I2S channels block light sleep only during that window.
#define HOLD_OPEN_MS 2000

static void audio_task(void *arg)
{
    (void)arg;
    uint32_t consumed = 0;
    bool open = false;
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, open ? pdMS_TO_TICKS(HOLD_OPEN_MS) : portMAX_DELAY) == 0) {
            esp_codec_dev_close(s_spk);  // idle for HOLD_OPEN_MS
            open = false;
            continue;
        }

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
        if (gen == consumed) continue;
        consumed = gen;
        if (count == 0) continue;

        if (!open) {
            esp_codec_dev_sample_info_t fs = {
                .bits_per_sample = 16,
                .channel = 1,
                .sample_rate = SAMPLE_RATE,
            };
            if (esp_codec_dev_open(s_spk, &fs) != ESP_CODEC_DEV_OK) {
                ESP_LOGE(TAG, "codec open failed");
                continue;
            }
            esp_codec_dev_set_out_vol(s_spk, CODEC_OUT_VOL);
            open = true;
        }
        play_pattern(notes, count, volume, gen);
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
    if (!s_task) return;
    // Also drop the queued pattern: if the audio task has not picked it up yet (it may be
    // closing the codec after the previous chime), bumping the generation alone would let
    // it start, and play in full, after the stop.
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_count = 0;
    s_generation++;
    xSemaphoreGive(s_lock);
}
