#include <string.h>
#include "device.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"
typedef struct { char tasks[MAX_TASKS][TEXT_LEN], hist[MAX_HIST][TEXT_LEN]; int ntasks, nhist, done; int32_t day; } day_t;
typedef struct { settings_t s; int32_t utc_off; } saved_t;
static nvs_handle_t h;
static volatile bool save_day;
static SemaphoreHandle_t one;                    // two threads may save at once

static void put(const char *k, const void *d, size_t n) {
    esp_err_t e = nvs_set_blob(h, k, d, n);
    if (e == ESP_OK) e = nvs_commit(h);
    if (e != ESP_OK) ESP_LOGE("store", "%s: %s", k, esp_err_to_name(e));
}
void store_load(void) {
    one = xSemaphoreCreateMutex();
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { ESP_ERROR_CHECK(nvs_flash_erase()); e = nvs_flash_init(); }
    ESP_ERROR_CHECK(e);
    ESP_ERROR_CHECK(nvs_open("pal", NVS_READWRITE, &h));
    strcpy(A.set.animal, "cat"); strcpy(A.set.claude_model, "claude-opus-5-6"); A.set.brightness = 80;
    static saved_t s; size_t n = sizeof s;
    if (nvs_get_blob(h, "settings1", &s, &n) == ESP_OK && n == sizeof s) { A.set = s.s; A.utc_off = s.utc_off; }
    static day_t d; n = sizeof d;
    if (nvs_get_blob(h, "day1", &d, &n) == ESP_OK && n == sizeof d) {
        memcpy(A.tasks, d.tasks, sizeof d.tasks); memcpy(A.hist, d.hist, sizeof d.hist);
        A.ntasks = d.ntasks; A.nhist = d.nhist; A.done = d.done; A.done_day = d.day;
    }
}
void store_settings(void) {
    static saved_t s; xSemaphoreTake(one, portMAX_DELAY); app_lock(); s.s = A.set; s.utc_off = A.utc_off; app_unlock();
    put("settings1", &s, sizeof s); xSemaphoreGive(one);
}
void plat_save_tasks(void) { save_day = true; }  // the screen never waits for the flash
void store_tick(void) {
    static day_t d;
    if (!save_day) return;
    save_day = false; app_lock();
    memcpy(d.tasks, A.tasks, sizeof d.tasks); memcpy(d.hist, A.hist, sizeof d.hist);
    d.ntasks = A.ntasks; d.nhist = A.nhist; d.done = A.done; d.day = A.done_day; app_unlock();
    put("day1", &d, sizeof d);
}
bool store_text(const char *k, char *b, size_t n, bool write) {
    if (!write) return nvs_get_str(h, k, b, &n) == ESP_OK;
    return nvs_set_str(h, k, b) == ESP_OK && nvs_commit(h) == ESP_OK;
}
