// Stands in for the screen, knob and Wi-Fi when the real program runs on a simulated chip (POCKET_NO_BOARD).
// Port 8081: /go?turn=2&press=1&tap=240,300&t=<unix time>  and  /shot (the screen, raw RGB565).
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "board.h"
#include "device.h"
#include "esp_eth.h"
#include "esp_eth_netif_glue.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static uint16_t *fb; static atomic_int turns, presses, tap = -1, frames;
void board_init(void) { fb = heap_caps_calloc(480 * 480, 2, MALLOC_CAP_SPIRAM); }
uint16_t *board_canvas(void) { return fb; }
void board_show(void) { frames++; }
void board_light(int p) { (void)p; }
void board_glow(int p) { (void)p; }
int board_turns(void) { return atomic_exchange(&turns, 0); }
bool board_button(void) { if (!presses) return false; presses--; return true; }
touch_t board_touch(int *x, int *y) { int t = atomic_exchange(&tap, -1); if (t < 0) return TOUCH_NONE; *x = t >> 16; *y = t & 65535; return TOUCH_TAP; }

const char *bench_url(const char *u) { static char bs[2][1200]; char *b = bs[!strncmp(u, "https://api.anthropic", 21)]; snprintf(b, 1200, "http://10.0.2.2:9000/%s", u + 8); return b; }
static esp_err_t go(httpd_req_t *r) {
    char q[160] = "", v[32], out[200];
    httpd_req_get_url_query_str(r, q, sizeof q);
    if (!httpd_query_key_value(q, "turn", v, sizeof v)) turns += atoi(v);
    if (!httpd_query_key_value(q, "press", v, sizeof v)) presses += atoi(v);
    if (!httpd_query_key_value(q, "tap", v, sizeof v)) tap = atoi(v) << 16 | atoi(strchr(v, ',') + 1);
    if (!httpd_query_key_value(q, "t", v, sizeof v)) { struct timeval t = {.tv_sec = atoll(v)}; settimeofday(&t, NULL); }
    if (!httpd_query_key_value(q, "refresh", v, sizeof v)) net_refresh(true, true, true);
    app_lock();
    snprintf(out, sizeof out, "{\"pin\":\"%s\",\"frames\":%d,\"fast\":%u,\"fastmin\":%u,\"big\":%u,\"meets\":%d,\"cover\":%d}", A.pin, (int)frames, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), A.nmeets, A.cover != NULL);
    app_unlock();
    return httpd_resp_sendstr(r, out);
}
static esp_err_t shot(httpd_req_t *r) { return httpd_resp_send(r, (char *)fb, 480 * 480 * 2); }
static void got_ip(void *a, esp_event_base_t b, int32_t id, void *d) {
    app_lock(); snprintf(A.ip, sizeof A.ip, IPSTR, IP2STR(&((ip_event_got_ip_t *)d)->ip_info.ip)); A.wifi = WIFI_ONLINE; A.changed = true; app_unlock();
}
void wifi_retry(void) {}
int wifi_scan(char n[][33], int max) { (void)max; strcpy(n[0], "Office"); strcpy(n[1], "Phone"); return 2; }
void wifi_start(void) {
    ESP_ERROR_CHECK(esp_netif_init()); ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_config_t nc = ESP_NETIF_DEFAULT_ETH(); esp_netif_t *n = esp_netif_new(&nc);
    eth_mac_config_t mc = ETH_MAC_DEFAULT_CONFIG(); eth_phy_config_t pc = ETH_PHY_DEFAULT_CONFIG(); pc.autonego_timeout_ms = 100;
    esp_eth_config_t ec = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mc), esp_eth_phy_new_dp83848(&pc)); esp_eth_handle_t e;
    ESP_ERROR_CHECK(esp_eth_driver_install(&ec, &e)); ESP_ERROR_CHECK(esp_netif_attach(n, esp_eth_new_netif_glue(e)));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, got_ip, NULL)); ESP_ERROR_CHECK(esp_eth_start(e));
    httpd_handle_t h; httpd_config_t c = HTTPD_DEFAULT_CONFIG(); c.server_port = 8081; c.ctrl_port = 32769;
    ESP_ERROR_CHECK(httpd_start(&h, &c));
    httpd_uri_t a = {"/go", HTTP_GET, go, NULL}, s = {"/shot", HTTP_GET, shot, NULL}; httpd_register_uri_handler(h, &a); httpd_register_uri_handler(h, &s);
}
