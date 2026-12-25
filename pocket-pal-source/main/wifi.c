// Joins one of two saved networks (work and phone hotspot, say). With none in reach it opens its own for the setup page.
#include <stdio.h>
#include <string.h>
#include "device.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
static const char *TAG = "wifi";
static EventGroupHandle_t ev;
#define GOT_IP 1
#define LOST 2
#define RETRY 4
static bool ap_on; static volatile int guests; static volatile bool scanning;

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        app_lock(); snprintf(A.ip, sizeof A.ip, IPSTR, IP2STR(&((ip_event_got_ip_t *)data)->ip_info.ip)); app_unlock();
        xEventGroupSetBits(ev, GOT_IP);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) xEventGroupSetBits(ev, LOST);
    else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) guests++;
    else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED && guests) guests--;
}
static void state(wifi_t s) { app_lock(); A.wifi = s; A.changed = true; app_unlock(); }
static void own_network(bool on) {
    if (on == ap_on) return;
    if (on) {
        wifi_config_t c = {.ap = {.max_connection = 2, .authmode = WIFI_AUTH_WPA2_PSK, .channel = 6}};
        strcpy((char *)c.ap.ssid, A.ap_name); strcpy((char *)c.ap.password, A.ap_pass);
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA)); ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &c));
    } else ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ap_on = on; guests = 0;
}
static bool join(int slot) {
    wifi_config_t c = {0};
    app_lock(); memcpy(c.sta.ssid, A.set.ssid[slot], 32); memcpy(c.sta.password, A.set.pass[slot], 64); app_unlock();
    if (!c.sta.ssid[0]) return false;
    c.sta.threshold.authmode = c.sta.password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    c.sta.pmf_cfg.capable = true; c.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_wifi_disconnect(); vTaskDelay(pdMS_TO_TICKS(100));
    if (esp_wifi_set_config(WIFI_IF_STA, &c) != ESP_OK) return false;
    for (int go = 0; go < 2; go++) {
        xEventGroupClearBits(ev, GOT_IP | LOST);
        if (esp_wifi_connect() != ESP_OK) return false;
        EventBits_t b = xEventGroupWaitBits(ev, GOT_IP | LOST, false, false, pdMS_TO_TICKS(15000));
        if (b & GOT_IP) return true;
    }
    return false;
}
static void task(void *arg) {
    for (int round = 0;; round++) {
        app_lock(); bool any = A.set.ssid[0][0] || A.set.ssid[1][0]; app_unlock();
        bool ok = false; xEventGroupClearBits(ev, RETRY);
        if (any && !(ap_on && guests && round)) {
            if (!ap_on) state(WIFI_JOINING);
            while (scanning) vTaskDelay(pdMS_TO_TICKS(100));
            ok = join(0) || join(1);
        }
        if (ok) {
            ESP_LOGI(TAG, "online"); vTaskDelay(pdMS_TO_TICKS(ap_on ? 1500 : 0)); own_network(false); state(WIFI_ONLINE);
            net_refresh(true, true, true);
            xEventGroupWaitBits(ev, LOST | RETRY, false, false, portMAX_DELAY);
            xEventGroupClearBits(ev, LOST); round = -1; continue;
        }
        if (!any || round) { own_network(true); state(WIFI_SETUP); }
        if (!any || round) xEventGroupWaitBits(ev, RETRY, false, false, pdMS_TO_TICKS(60000));
        if (xEventGroupGetBits(ev) & RETRY) round = -1;
    }
}
void wifi_retry(void) { xEventGroupSetBits(ev, RETRY); }
int wifi_scan(char names[][33], int max) {
    int n = 0; uint16_t k = 20; static wifi_ap_record_t r[20];
    scanning = true;
    if (esp_wifi_scan_start(NULL, true) == ESP_OK && esp_wifi_scan_get_ap_records(&k, r) == ESP_OK)
        for (int i = 0; i < k && n < max; i++) {
            bool seen = !r[i].ssid[0];
            for (int j = 0; j < n; j++) seen |= !strcmp(names[j], (char *)r[i].ssid);
            if (!seen) strcpy(names[n++], (char *)r[i].ssid);
        }
    scanning = false;
    return n;
}
void wifi_start(void) {
    uint8_t mac[6]; const char *c = "bdfgklmnprstvz", *v = "aeiou"; uint32_t q = esp_random(), n = esp_random();
    ev = xEventGroupCreate();
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(A.ap_name, sizeof A.ap_name, "PocketPal-%02X%02X", mac[4], mac[5]);
    snprintf(A.ap_pass, sizeof A.ap_pass, "%c%c%c%c%c-%04u", c[q % 14], v[q / 14 % 5], c[q / 70 % 14], v[q / 980 % 5], c[q / 4900 % 14], (unsigned)(n % 10000));
    ESP_ERROR_CHECK(esp_netif_init()); ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *sta = esp_netif_create_default_wifi_sta(); esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(sta, "pocket-pal");
    wifi_init_config_t ic = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&ic)); ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA)); ESP_ERROR_CHECK(esp_wifi_start());
    xTaskCreate(task, "wifi", 4096, NULL, 4, NULL);
}
