// Input polling task.
//
// The PWR key, PMIC IRQ, IMU INT1 and RTC INT all sit on the TCA9554, whose INT pin is
// not wired to the ESP32 (docs/hardware.md), so we poll it: one I2C read per cycle.
// BOOT (GPIO0) is a direct GPIO and is sampled in the same loop for uniform debouncing.
//
// PWR presses come from polling EXIO4. As a backup for taps too short to pass the
// debounce (seen by one poll or none), the AXP2101's own short-press IRQ is turned into
// a PWR_SHORT when polling did not report a press around the same time.

#include <string.h>

#include "board.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "kt/button.h"

static const char *TAG = "input";

#define DEBOUNCE_MS 30
#define PMIC_FALLBACK_WINDOW_MS 400

static QueueHandle_t s_queue;
static volatile uint32_t s_poll_ms = 50;
static board_input_raw_t s_raw;
static portMUX_TYPE s_raw_mux = portMUX_INITIALIZER_UNLOCKED;

static void emit(board_event_type_t type)
{
    const board_event_t ev = {.type = type, .at_us = esp_timer_get_time()};
    if (xQueueSend(s_queue, &ev, 0) != pdTRUE) ESP_LOGW(TAG, "queue full, dropped %s", board_event_name(type));
}

static void input_task(void *arg)
{
    (void)arg;
    kt_button_t pwr, boot;
    kt_button_init(&pwr, DEBOUNCE_MS, BOARD_PWR_LONG_MS);
    kt_button_init(&boot, DEBOUNCE_MS, BOARD_BOOT_LONG_MS);
    // Last poll at which the debounced PWR state was down. A raw sample alone does not
    // count: a tap seen by a single poll never passes the debounce, so the PMIC's
    // short-press IRQ has to stand in for it. Starts at "now" so the IRQ from the press
    // that powered the puck on is not turned into an event.
    int64_t last_pwr_seen_ms = esp_timer_get_time() / 1000;
    int64_t pmic_short_pending_ms = -1;
    bool pwr_armed = false;  // false until PWR is seen released once after boot
    uint32_t polls = 0, errors = 0;
    // Idle levels (PWR up, both active-low interrupt lines high) until the first good read.
    const uint8_t exio_idle = (1u << BOARD_EXIO_AXP_IRQ) | (1u << BOARD_EXIO_RTC_INT);
    uint8_t exio = exio_idle;
    int read_fails = 0;

    for (;;) {
        const int64_t now = esp_timer_get_time() / 1000;
        polls++;

        // A failed read keeps the last sample, so one bus glitch in the middle of a hold
        // does not look like a release (which would turn "cancel" into "pause"). If the
        // bus stays down, fall back to idle levels: a stale "pressed" must never grow
        // into a long press.
        uint8_t fresh = 0;
        if (board_exio_read(&fresh) == ESP_OK) {
            exio = fresh;
            read_fails = 0;
        } else {
            errors++;
            if (++read_fails >= 3) exio = exio_idle;
        }
        bool pwr_down = exio & (1u << BOARD_EXIO_PWR_KEY);
        const bool axp_irq = !(exio & (1u << BOARD_EXIO_AXP_IRQ));
        const bool boot_down = gpio_get_level(BOARD_BOOT_GPIO) == 0;

        // The press that switched the puck on is still held when we get here. It must not
        // start a timer (short) or cancel a restored one (long): ignore it until released.
        if (!pwr_armed) {
            if (pwr_down) last_pwr_seen_ms = now;
            else pwr_armed = true;
            pwr_down = false;
        }

        switch (kt_button_update(&pwr, pwr_down, now)) {
        case KT_BTN_SHORT:
            pmic_short_pending_ms = -1;
            emit(BOARD_EV_PWR_SHORT);
            break;
        case KT_BTN_LONG: emit(BOARD_EV_PWR_LONG); break;
        default: break;
        }
        if (kt_button_is_down(&pwr)) {
            last_pwr_seen_ms = now;
            pmic_short_pending_ms = -1;
        }
        switch (kt_button_update(&boot, boot_down, now)) {
        case KT_BTN_SHORT: emit(BOARD_EV_BOOT_SHORT); break;
        case KT_BTN_LONG: emit(BOARD_EV_BOOT_LONG); break;
        default: break;
        }

        if (axp_irq) {
            const uint32_t irq = board_pmic_take_irqs();
            if (irq & BOARD_PMIC_IRQ_VBUS_IN) emit(BOARD_EV_VBUS_IN);
            if (irq & BOARD_PMIC_IRQ_VBUS_OUT) emit(BOARD_EV_VBUS_OUT);
            if (irq & BOARD_PMIC_IRQ_CHG_START) emit(BOARD_EV_CHARGE_START);
            if (irq & BOARD_PMIC_IRQ_CHG_DONE) emit(BOARD_EV_CHARGE_DONE);
            if (irq & BOARD_PMIC_IRQ_PKEY_LONG) emit(BOARD_EV_PMIC_PKEY_LONG);
            if (irq & BOARD_PMIC_IRQ_PKEY_SHORT) {
                emit(BOARD_EV_PMIC_PKEY_SHORT);
                if (now - last_pwr_seen_ms > PMIC_FALLBACK_WINDOW_MS) {
                    pmic_short_pending_ms = now;  // give polling a moment to catch up
                }
            }
        }
        if (pmic_short_pending_ms >= 0 && now - pmic_short_pending_ms >= 150) {
            pmic_short_pending_ms = -1;
            ESP_LOGI(TAG, "PWR tap seen only by PMIC; synthesizing short press");
            emit(BOARD_EV_PWR_SHORT);
        }

        portENTER_CRITICAL(&s_raw_mux);
        s_raw.exio = exio;
        s_raw.pwr = pwr_down;
        s_raw.boot = boot_down;
        s_raw.axp_irq = axp_irq;
        s_raw.imu_int1 = exio & (1u << BOARD_EXIO_IMU_INT1);
        s_raw.rtc_int = !(exio & (1u << BOARD_EXIO_RTC_INT));
        s_raw.polls = polls;
        s_raw.i2c_errors = errors;
        portEXIT_CRITICAL(&s_raw_mux);

        vTaskDelay(pdMS_TO_TICKS(s_poll_ms));
    }
}

esp_err_t board_input_start(uint32_t poll_ms)
{
    if (s_queue) return ESP_OK;
    s_poll_ms = poll_ms;
    const gpio_config_t boot = {
        .pin_bit_mask = 1ULL << BOARD_BOOT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,  // external 10k too
    };
    gpio_config(&boot);
    s_queue = xQueueCreate(16, sizeof(board_event_t));
    if (!s_queue) return ESP_ERR_NO_MEM;
    // Drain anything the PMIC latched before we started (e.g. the power-on key press).
    board_pmic_take_irqs();
    return xTaskCreatePinnedToCore(input_task, "input", 4096, NULL, 5, NULL, 0) == pdPASS ? ESP_OK
                                                                                         : ESP_ERR_NO_MEM;
}

void board_input_set_poll_ms(uint32_t poll_ms)
{
    s_poll_ms = poll_ms < 10 ? 10 : poll_ms;
}

bool board_input_get(board_event_t *ev, TickType_t wait)
{
    return s_queue && xQueueReceive(s_queue, ev, wait) == pdTRUE;
}

void board_input_raw(board_input_raw_t *out)
{
    portENTER_CRITICAL(&s_raw_mux);
    *out = s_raw;
    portEXIT_CRITICAL(&s_raw_mux);
}

const char *board_event_name(board_event_type_t t)
{
    switch (t) {
    case BOARD_EV_PWR_SHORT: return "PWR short";
    case BOARD_EV_PWR_LONG: return "PWR long";
    case BOARD_EV_BOOT_SHORT: return "BOOT short";
    case BOARD_EV_BOOT_LONG: return "BOOT long";
    case BOARD_EV_VBUS_IN: return "VBUS in";
    case BOARD_EV_VBUS_OUT: return "VBUS out";
    case BOARD_EV_CHARGE_START: return "charge start";
    case BOARD_EV_CHARGE_DONE: return "charge done";
    case BOARD_EV_PMIC_PKEY_SHORT: return "PMIC key short";
    case BOARD_EV_PMIC_PKEY_LONG: return "PMIC key long";
    }
    return "?";
}
