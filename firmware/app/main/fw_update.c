// Firmware update over Wi-Fi (hal.h, "Firmware update"). Settings > FIRMWARE UPDATE joins
// Wi-Fi and serves a one-page form; the browser POSTs the .bin to /update with the code shown
// on the puck. The upload is written straight into the app slot not running, checked by
// esp_ota_end(), and booted on trial. fw_update_service() confirms a trial image once it has
// run for a while; until then any reset goes back to the previous firmware.
//
// The UI task calls hal_update_*() and fw_update_service(). The HTTP server's own task runs
// the handlers; the two share s_st under s_mux.

#include "fw_update.h"

#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "hal.h"
#include "net_time.h"
#include "radio.h"

static const char *TAG = "fw_update";

#define JOIN_RETRY_US (8LL * 1000000)       // no address yet: ask the access point again
#define JOIN_GIVE_UP_US (45LL * 1000000)
#define RESTART_AFTER_US (1500LL * 1000)    // let the browser get its answer first
#define CONFIRM_AFTER_US (20LL * 1000000)   // a trial image that ran this long is kept
#define MAX_WRONG_CODES 3                   // then a new code, so it cannot be guessed
#define RECV_TIMEOUTS 5                     // 10 s each: give up on a stalled upload

static char s_ssid[33], s_pass[64];
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static hal_update_status_t s_st;    // guarded by s_mux
static int64_t s_restart_at_us;     // guarded by s_mux; 0: no restart planned
static int s_wrong_codes;           // HTTP task only
static httpd_handle_t s_httpd;
static bool s_active, s_confirmed;
static bool s_radio;                // holding RADIO_OTA (joined or joining)
static int64_t s_join_started_us, s_join_retry_us;

static void set_status(hal_update_phase_t phase, int percent, const char *message)
{
    portENTER_CRITICAL(&s_mux);
    s_st.phase = phase;
    s_st.percent = percent;
    snprintf(s_st.message, sizeof s_st.message, "%s", message ? message : "");
    portEXIT_CRITICAL(&s_mux);
}

static hal_update_phase_t phase(void)
{
    portENTER_CRITICAL(&s_mux);
    hal_update_phase_t p = s_st.phase;
    portEXIT_CRITICAL(&s_mux);
    return p;
}

static void new_code(void)
{
    char code[8];
    snprintf(code, sizeof code, "%04u", (unsigned)(esp_random() % 10000));
    portENTER_CRITICAL(&s_mux);
    memcpy(s_st.code, code, sizeof code);
    portEXIT_CRITICAL(&s_mux);
}

// ---- HTTP handlers (server task) --------------------------------------------------

static const char k_page_head[] =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'><title>Puck update</title>"
    "<style>body{font:17px system-ui,sans-serif;margin:2em auto;max-width:26em;padding:0 1em}"
    "input,button{font:inherit;display:block;margin:.6em 0;width:100%}"
    "button{padding:.6em}progress{width:100%}</style></head><body>";
static const char k_page_form[] =
    "<form id=f><label>Firmware file (puck.bin)<input type=file id=file accept=.bin required></label>"
    "<label>Code on the puck's screen<input id=code inputmode=numeric autocomplete=off required></label>"
    "<button id=go>Upload</button></form><progress id=bar max=100 value=0 hidden></progress><p id=msg></p>"
    "<script>"
    "f.onsubmit=e=>{e.preventDefault();go.disabled=true;msg.textContent='Uploading...';"
    "const x=new XMLHttpRequest();x.open('POST','/update');x.setRequestHeader('X-Code',code.value.trim());"
    "x.upload.onprogress=e=>{bar.hidden=false;bar.value=e.loaded*100/e.total};"
    "x.onload=()=>{msg.textContent=x.status==200?'Done. The puck restarts with the new firmware.'"
    ":'Failed: '+x.responseText;go.disabled=x.status==200};"
    "x.onerror=()=>{msg.textContent='Connection lost. Check the puck, then try again.';go.disabled=false};"
    "x.send(file.files[0])};"
    "</script></body></html>";

static esp_err_t page_get(httpd_req_t *req)
{
    char mid[160];
    portENTER_CRITICAL(&s_mux);
    char version[sizeof s_st.version];
    memcpy(version, s_st.version, sizeof version);
    portEXIT_CRITICAL(&s_mux);
    snprintf(mid, sizeof mid, "<h1>Puck %d</h1><p>Running firmware %s</p>", hal_puck_config()->id, version);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr_chunk(req, k_page_head);
    httpd_resp_sendstr_chunk(req, mid);
    httpd_resp_sendstr_chunk(req, k_page_form);
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t reply(httpd_req_t *req, const char *status, const char *text)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, text);
}

// Read exactly `want` bytes (fewer only at the end of the body). -1 on a broken upload.
static int recv_full(httpd_req_t *req, char *buf, int want)
{
    int got = 0, timeouts = 0;
    while (got < want) {
        int n = httpd_req_recv(req, buf + got, want - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < RECV_TIMEOUTS) continue;
        if (n <= 0) return -1;
        got += n;
        timeouts = 0;
    }
    return got;
}

// The first bytes of an app image: header, first segment header, then the app description.
#define DESC_OFFSET (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))

static const char *check_image(const char *buf, int len)
{
    if (len < (int)(DESC_OFFSET + sizeof(esp_app_desc_t))) return "File too short to be firmware";
    const esp_image_header_t *h = (const esp_image_header_t *)buf;
    if (h->magic != ESP_IMAGE_HEADER_MAGIC) return "Not an ESP32 firmware image";
    if (h->chip_id != ESP_CHIP_ID_ESP32S3) return "Firmware is for a different chip";
    const esp_app_desc_t *d = (const esp_app_desc_t *)(buf + DESC_OFFSET);
    if (d->magic_word != ESP_APP_DESC_MAGIC_WORD) return "Not an app image (bootloader or data?)";
    if (strncmp(d->project_name, esp_app_get_description()->project_name, sizeof d->project_name) != 0) {
        return "Not the timer firmware (wrong project, e.g. the bring-up app)";
    }
    return NULL;
}

static esp_err_t update_post(httpd_req_t *req)
{
    char code[8] = "", want[8];
    portENTER_CRITICAL(&s_mux);
    memcpy(want, s_st.code, sizeof want);
    const hal_update_phase_t ph = s_st.phase;
    portEXIT_CRITICAL(&s_mux);
    if (ph != HAL_UPDATE_WAITING && ph != HAL_UPDATE_FAILED) return reply(req, "409 Conflict", "Puck is busy");
    if (httpd_req_get_hdr_value_str(req, "X-Code", code, sizeof code) != ESP_OK || strcmp(code, want) != 0) {
        if (++s_wrong_codes >= MAX_WRONG_CODES) {
            s_wrong_codes = 0;
            new_code();
            ESP_LOGW(TAG, "too many wrong codes: new code on screen");
            return reply(req, "403 Forbidden", "Wrong code. The puck now shows a new one.");
        }
        return reply(req, "403 Forbidden", "Wrong code");
    }
    s_wrong_codes = 0;

    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    const size_t total = req->content_len;
    if (!slot) return reply(req, "500 Internal Server Error", "No update slot (old partition table?)");
    if (total == 0 || total > slot->size) return reply(req, "400 Bad Request", "File empty or too big");

    static char buf[4096];  // one upload at a time: the server runs a single task
    set_status(HAL_UPDATE_RECEIVING, 0, "");
    ESP_LOGI(TAG, "receiving %u bytes into %s", (unsigned)total, slot->label);
    const char *fail = NULL;
    esp_ota_handle_t ota = 0;
    size_t done = 0;
    while (done < total && !fail) {
        const int want_n = total - done < sizeof buf ? (int)(total - done) : (int)sizeof buf;
        const int n = recv_full(req, buf, want_n);
        if (n <= 0) {
            fail = "Upload interrupted";
            break;
        }
        if (done == 0) {
            fail = check_image(buf, n);
            if (fail) break;
            esp_err_t err = esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &ota);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "ota begin: %s", esp_err_to_name(err));
                fail = "Could not prepare the update slot";
                ota = 0;
                break;
            }
        }
        if (esp_ota_write(ota, buf, n) != ESP_OK) {
            fail = "Flash write failed";
            break;
        }
        done += n;
        set_status(HAL_UPDATE_RECEIVING, (int)(done * 100 / total), "");
    }
    if (!fail) {
        esp_err_t err = esp_ota_end(ota);
        ota = 0;
        if (err == ESP_ERR_OTA_VALIDATE_FAILED) fail = "Image is damaged (checksum failed)";
        else if (err != ESP_OK) fail = "Could not finish the update";
        else if (esp_ota_set_boot_partition(slot) != ESP_OK) fail = "Could not switch to the new firmware";
    }
    if (ota) esp_ota_abort(ota);
    if (fail) {
        ESP_LOGW(TAG, "update failed: %s", fail);
        set_status(HAL_UPDATE_FAILED, 0, "UPLOAD FAILED: TRY AGAIN");
        return reply(req, "400 Bad Request", fail);
    }
    ESP_LOGI(TAG, "update written to %s; restarting", slot->label);
    set_status(HAL_UPDATE_RESTARTING, 100, "");
    portENTER_CRITICAL(&s_mux);
    s_restart_at_us = esp_timer_get_time() + RESTART_AFTER_US;
    portEXIT_CRITICAL(&s_mux);
    return reply(req, "200 OK", "OK");
}

static bool start_server(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 6144;
    cfg.recv_wait_timeout = 10;
    cfg.lru_purge_enable = true;
    if (httpd_start(&s_httpd, &cfg) != ESP_OK) {
        s_httpd = NULL;
        return false;
    }
    static const httpd_uri_t page = {.uri = "/", .method = HTTP_GET, .handler = page_get};
    static const httpd_uri_t upload = {.uri = "/update", .method = HTTP_POST, .handler = update_post};
    httpd_register_uri_handler(s_httpd, &page);
    httpd_register_uri_handler(s_httpd, &upload);
    return true;
}

// ---- UI task ----------------------------------------------------------------------

void fw_update_init(const char *ssid, const char *pass)
{
    snprintf(s_ssid, sizeof s_ssid, "%s", ssid);
    snprintf(s_pass, sizeof s_pass, "%s", pass);
    const esp_partition_t *run = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "running %s from %s", esp_app_get_description()->version, run ? run->label : "?");
}

bool fw_update_active(void)
{
    return s_active;
}

static void connect(void)
{
    wifi_config_t wc = {0};
    memcpy(wc.sta.ssid, s_ssid, strlen(s_ssid));
    memcpy(wc.sta.password, s_pass, strlen(s_pass));
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.failure_retry_cnt = 2;
    if (esp_wifi_set_config(WIFI_IF_STA, &wc) != ESP_OK || esp_wifi_connect() != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi connect request failed; retrying");
    }
}

static void leave_wifi(void)
{
    if (!s_radio) return;
    esp_wifi_disconnect();
    radio_release(RADIO_OTA);
    s_radio = false;
}

bool hal_update_start(void)
{
    if (s_active) return true;
    portENTER_CRITICAL(&s_mux);
    memset(&s_st, 0, sizeof s_st);
    snprintf(s_st.version, sizeof s_st.version, "%s", esp_app_get_description()->version);
    portEXIT_CRITICAL(&s_mux);
    new_code();
    s_wrong_codes = 0;
    s_active = true;
    if (!s_ssid[0]) {
        set_status(HAL_UPDATE_FAILED, 0, "NO WI-FI SET UP");
        return false;
    }
    if (net_time_busy()) net_time_complete(false);  // its disconnect would drop us; it retries later
    if (!radio_acquire(RADIO_OTA)) {
        set_status(HAL_UPDATE_FAILED, 0, "WI-FI WOULD NOT START");
        return false;
    }
    s_radio = true;
    set_status(HAL_UPDATE_JOINING, 0, "");
    s_join_started_us = esp_timer_get_time();
    s_join_retry_us = s_join_started_us + JOIN_RETRY_US;
    connect();
    return true;
}

void hal_update_stop(void)
{
    if (!s_active) return;
    const hal_update_phase_t p = phase();
    if (p == HAL_UPDATE_RECEIVING || p == HAL_UPDATE_RESTARTING) return;
    if (s_httpd) httpd_stop(s_httpd);
    s_httpd = NULL;
    leave_wifi();
    s_active = false;
    set_status(HAL_UPDATE_OFF, 0, "");
}

void hal_update_get(hal_update_status_t *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_st;
    portEXIT_CRITICAL(&s_mux);
}

static void join_poll(int64_t now)
{
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    wifi_ap_record_t ap;
    if (sta && esp_wifi_sta_get_ap_info(&ap) == ESP_OK && esp_netif_get_ip_info(sta, &ip) == ESP_OK && ip.ip.addr) {
        if (!start_server()) {
            set_status(HAL_UPDATE_FAILED, 0, "WEB SERVER WOULD NOT START");
            return;
        }
        portENTER_CRITICAL(&s_mux);
        snprintf(s_st.address, sizeof s_st.address, IPSTR, IP2STR(&ip.ip));
        s_st.phase = HAL_UPDATE_WAITING;
        portEXIT_CRITICAL(&s_mux);
        ESP_LOGI(TAG, "upload page at http://" IPSTR "/", IP2STR(&ip.ip));
        return;
    }
    if (now - s_join_started_us >= JOIN_GIVE_UP_US) {
        leave_wifi();
        set_status(HAL_UPDATE_FAILED, 0, "WI-FI NOT REACHED");
    } else if (now >= s_join_retry_us) {
        s_join_retry_us = now + JOIN_RETRY_US;
        esp_wifi_disconnect();
        connect();
    }
}

void fw_update_service(void)
{
    const int64_t now = esp_timer_get_time();
    if (!s_confirmed && now >= CONFIRM_AFTER_US) {
        s_confirmed = true;
        esp_ota_img_states_t st;
        const esp_partition_t *run = esp_ota_get_running_partition();
        if (run && esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
            if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) ESP_LOGI(TAG, "new firmware confirmed");
            else ESP_LOGE(TAG, "could not confirm new firmware; next reset goes back");
        }
    }
    portENTER_CRITICAL(&s_mux);
    const int64_t restart_at = s_restart_at_us;
    portEXIT_CRITICAL(&s_mux);
    if (restart_at && now >= restart_at) {
        ESP_LOGI(TAG, "restarting into the new firmware");
        if (s_httpd) httpd_stop(s_httpd);
        esp_wifi_disconnect();
        esp_restart();
    }
    if (s_active && phase() == HAL_UPDATE_JOINING) join_poll(now);
}
