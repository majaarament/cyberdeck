#include <math.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "device.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gfx.h"
#include "ui.h"

app_t A;
const char *FIRMWARE = "1.0";
static SemaphoreHandle_t lock;
void app_lock(void) { xSemaphoreTakeRecursive(lock, portMAX_DELAY); }
void app_unlock(void) { xSemaphoreGiveRecursive(lock); }

static const esp_partition_t *assets;
static bool read_assets(uint32_t off, void *buf, uint32_t n) { return esp_partition_read(assets, off, buf, n) == ESP_OK; }

static void clock_tick(void) { time_t t = time(NULL); A.ms = (uint32_t)(esp_timer_get_time() / 1000); A.now = t > 1700000000 ? t : 0; }

static void screen_task(void *arg) {
    int light = -1; TickType_t next = xTaskGetTickCount();
    for (;;) {
        int x, y, turned = board_turns(); bool pressed = board_button(); touch_t f = board_touch(&x, &y);
        app_lock(); clock_tick();
        for (; turned > 0; turned--) ui_turn(1);
        for (; turned < 0; turned++) ui_turn(-1);
        if (pressed) ui_press();
        if (f == TOUCH_TAP) ui_tap(x, y); else if (f == TOUCH_LEFT) ui_turn(1); else if (f == TOUCH_RIGHT) ui_turn(-1);
        if (A.animal_changed) { A.animal_changed = false; if (!assets_animal(A.set.animal)) ESP_LOGE("main", "no animal %s", A.set.animal); A.changed = true; }
        bool draw = ui_step();
        if (draw) ui_draw(board_canvas());
        int want = A.backlight; bool glow = A.glow;
        app_unlock();
        if (draw) board_show();
        if (want != light) { light = want; board_light(light); }
        board_glow(glow ? 20 + (int)(20 * sinf(esp_timer_get_time() / 600000.f)) : 0);
        if (!xTaskDelayUntil(&next, pdMS_TO_TICKS(20))) next = xTaskGetTickCount();
    }
}
void app_main(void) {
    lock = xSemaphoreCreateRecursiveMutex();
    store_load();
    assets = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "assets");
    if (!assets || !assets_open(read_assets)) { ESP_LOGE("main", "the pictures are missing: flash the whole file again"); return; }
    if (!assets_animal(A.set.animal)) { strcpy(A.set.animal, "cat"); ESP_ERROR_CHECK(assets_animal("cat") ? ESP_OK : ESP_FAIL); }
    board_init();
    clock_tick();
    A.wifi = A.set.ssid[0][0] || A.set.ssid[1][0] ? WIFI_JOINING : WIFI_SETUP;
    wifi_start(); web_start(); net_start();
    app_lock(); clock_tick(); ui_init(); app_unlock();
    xTaskCreatePinnedToCore(screen_task, "screen", 6144, NULL, 6, NULL, 1);
    ESP_LOGI("main", "running, %u KB fast and %u KB big memory free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
    for (;;) { store_tick(); vTaskDelay(pdMS_TO_TICKS(500)); }
}
