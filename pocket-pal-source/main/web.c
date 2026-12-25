// The page on the phone. On the knob's own Wi-Fi (password on its screen) it is open; on a shared network it asks for the code on the screen.
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "device.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "gfx.h"
#include "lwip/sockets.h"
extern const char page_start[] asm("_binary_page_html_start");
static char session[33]; static int wrong; static int64_t locked;

static void new_pin(void) { app_lock(); snprintf(A.pin, sizeof A.pin, "%06u", (unsigned)(esp_random() % 1000000)); A.changed = true; app_unlock(); }
static bool allowed(httpd_req_t *r) {
    char c[33]; size_t n = sizeof c;
    struct sockaddr_storage a; socklen_t l = sizeof a; uint32_t to = 0;               // which of the knob's addresses was asked
    if (!getsockname(httpd_req_to_sockfd(r), (struct sockaddr *)&a, &l)) {
        if (a.ss_family == AF_INET) to = ((struct sockaddr_in *)&a)->sin_addr.s_addr;
        else if (a.ss_family == AF_INET6) memcpy(&to, (uint8_t *)&((struct sockaddr_in6 *)&a)->sin6_addr + 12, 4);
    }
    app_lock(); bool own = A.wifi != WIFI_ONLINE; app_unlock();
    if (own && to == inet_addr("192.168.4.1")) return true;
    if (httpd_req_get_cookie_val(r, "pal", c, &n) != ESP_OK || strlen(c) != 32) return false;
    int d = 0; for (int i = 0; i < 32; i++) d |= c[i] ^ session[i];
    return !d;
}
static esp_err_t json(httpd_req_t *r, cJSON *o) {
    char *s = cJSON_PrintUnformatted(o); cJSON_Delete(o);
    httpd_resp_set_type(r, "application/json"); httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    esp_err_t e = httpd_resp_sendstr(r, s ? s : "{}"); free(s);
    return e;
}
static esp_err_t say(httpd_req_t *r, const char *error) { cJSON *o = cJSON_CreateObject(); if (error) cJSON_AddStringToObject(o, "error", error); else cJSON_AddTrueToObject(o, "ok"); return json(r, o); }
static cJSON *body(httpd_req_t *r) {
    char h[8]; if (httpd_req_get_hdr_value_str(r, "X-Pal", h, sizeof h) != ESP_OK || r->content_len > 4096) return NULL;     // other web pages can't send this header
    char *b = malloc(r->content_len + 1); size_t n = 0; int k = 1;
    while (b && n < r->content_len && (k = httpd_req_recv(r, b + n, r->content_len - n)) > 0) n += k;
    cJSON *o = NULL; if (b && n == r->content_len) { b[n] = 0; o = cJSON_Parse(b); }
    free(b);
    return o;
}
static esp_err_t page(httpd_req_t *r) { httpd_resp_set_type(r, "text/html; charset=utf-8"); httpd_resp_set_hdr(r, "X-Frame-Options", "DENY"); return httpd_resp_sendstr(r, page_start); }
static void list(cJSON *o, const char *k, char v[][TEXT_LEN], int n) { cJSON *a = cJSON_AddArrayToObject(o, k); for (int i = 0; i < n; i++) cJSON_AddItemToArray(a, cJSON_CreateString(v[i])); }
static esp_err_t get_state(httpd_req_t *r) {
    cJSON *o = cJSON_CreateObject();
    if (!allowed(r)) { cJSON_AddTrueToObject(o, "locked"); return json(r, o); }
    char names[8][16]; int n = assets_animal_names(names, 8);
    app_lock();
    cJSON_AddBoolToObject(o, "online", A.wifi == WIFI_ONLINE); cJSON_AddStringToObject(o, "version", FIRMWARE);
    cJSON *a = cJSON_AddArrayToObject(o, "animals"); for (int i = 0; i < n; i++) cJSON_AddItemToArray(a, cJSON_CreateString(names[i]));
    a = cJSON_AddArrayToObject(o, "ssid"); for (int i = 0; i < 2; i++) cJSON_AddItemToArray(a, cJSON_CreateString(A.set.ssid[i]));
    cJSON_AddStringToObject(o, "animal", A.set.animal); cJSON_AddStringToObject(o, "city", A.set.city); cJSON_AddNumberToObject(o, "weather", A.wx_state); cJSON_AddNumberToObject(o, "calendar", A.cal_state);
    cJSON_AddBoolToObject(o, "fahrenheit", A.set.fahrenheit); cJSON_AddBoolToObject(o, "h12", A.set.h12); cJSON_AddNumberToObject(o, "brightness", A.set.brightness);
    cJSON_AddBoolToObject(o, "claude", A.set.claude_key[0]); cJSON_AddStringToObject(o, "model", A.set.claude_model);      // secrets are never sent back
    cJSON_AddStringToObject(o, "spotify_id", A.set.spotify_id); cJSON_AddBoolToObject(o, "spotify", A.set.spotify_refresh[0]);
    list(o, "tasks", A.tasks, A.ntasks); list(o, "done", A.hist, A.nhist);
    cJSON_AddStringToObject(o, "question", A.question); cJSON_AddStringToObject(o, "answer", A.waiting ? "" : A.answer); cJSON_AddBoolToObject(o, "waiting", A.waiting);
    app_unlock();
    return json(r, o);
}
static esp_err_t post_pin(httpd_req_t *r) {
    cJSON *o = body(r); const cJSON *p = cJSON_GetObjectItem(o, "pin"); const char *err = "That's not the code on the screen."; int64_t now = esp_timer_get_time() / 1000000; char ck[100];
    if (now < locked) err = "Too many tries. Wait a minute, then use the new code on the screen.";
    else if (cJSON_IsString(p) && !strcmp(p->valuestring, A.pin)) {
        err = NULL; wrong = 0; new_pin();
        snprintf(ck, sizeof ck, "pal=%s; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict", session); httpd_resp_set_hdr(r, "Set-Cookie", ck);
    } else if (++wrong >= 5) { wrong = 0; locked = now + 60; new_pin(); }
    cJSON_Delete(o);
    return say(r, err);
}
static bool take(const cJSON *o, const char *k, char *out, size_t n, const char **err) {      // false when the field isn't there
    const cJSON *v = cJSON_GetObjectItem(o, k); char *s;
    if (!cJSON_IsString(v)) return false;
    s = v->valuestring; while (*s == ' ') s++;
    size_t len = strlen(s); while (len && (uint8_t)s[len - 1] <= ' ') len--;
    if (len >= n) { *err = "One of those is too long to be right."; return false; }
    for (size_t i = 0; i < len; i++) if ((uint8_t)s[i] < ' ') { *err = "There is a strange character in there."; return false; }
    memcpy(out, s, len); out[len] = 0;
    return true;
}
static esp_err_t post_settings(httpd_req_t *r) {
    if (!allowed(r)) return say(r, "locked");
    cJSON *o = body(r); const cJSON *v; const char *err = NULL; bool wifi = false, wx = false, cal = false, mu = false; static settings_t s;
    if (!o) return say(r, "That didn't arrive in one piece. Try again?");
    app_lock(); s = A.set;
    int slot = (v = cJSON_GetObjectItem(o, "slot")) && v->valueint == 1;
    if (take(o, "ssid", s.ssid[slot], sizeof s.ssid[0], &err)) { wifi = true; s.pass[slot][0] = 0; v = cJSON_GetObjectItem(o, "pass"); if (cJSON_IsString(v) && strlen(v->valuestring) < sizeof s.pass[0]) strcpy(s.pass[slot], v->valuestring); }
    if (take(o, "animal", s.animal, sizeof s.animal, &err)) { if (!s.animal[0]) strcpy(s.animal, A.set.animal); A.animal_changed = true; }
    if (take(o, "city", s.city, sizeof s.city, &err) && strcmp(s.city, A.set.city)) { s.has_place = false; wx = true; A.nhours = 0; A.wx_state = s.city[0] ? SRC_WAIT : SRC_OFF; }
    if (take(o, "calendar", s.calendar, sizeof s.calendar, &err)) {
        if (!strncmp(s.calendar, "webcal://", 9)) { memmove(s.calendar + 8, s.calendar + 9, strlen(s.calendar + 9) + 1); memcpy(s.calendar, "https://", 8); }
        if (s.calendar[0] && strncmp(s.calendar, "https://", 8)) err = "The calendar address should start with https://";
        cal = true;
    }
    if (take(o, "claude_key", s.claude_key, sizeof s.claude_key, &err) && s.claude_key[0] && strncmp(s.claude_key, "sk-ant-", 7)) err = "A Claude key starts with sk-ant-";
    if (take(o, "model", s.claude_model, sizeof s.claude_model, &err) && strncmp(s.claude_model, "claude-", 7)) err = "That isn't a Claude model.";
    if (take(o, "spotify_id", s.spotify_id, sizeof s.spotify_id, &err) && strcmp(s.spotify_id, A.set.spotify_id)) { s.spotify_refresh[0] = 0; mu = true; }
    if (cJSON_IsTrue(cJSON_GetObjectItem(o, "spotify_off"))) { s.spotify_refresh[0] = 0; mu = true; }
    if (cJSON_IsBool(v = cJSON_GetObjectItem(o, "fahrenheit"))) { wx |= s.fahrenheit != cJSON_IsTrue(v); s.fahrenheit = cJSON_IsTrue(v); }
    if (cJSON_IsBool(v = cJSON_GetObjectItem(o, "h12"))) s.h12 = cJSON_IsTrue(v);
    if (cJSON_IsNumber(v = cJSON_GetObjectItem(o, "brightness")) && v->valueint >= 10 && v->valueint <= 100) s.brightness = v->valueint;
    if (cJSON_IsNumber(v = cJSON_GetObjectItem(o, "utc_off")) && !s.has_place && abs(v->valueint) <= 50400) A.utc_off = v->valueint;
    if (!err) { A.set = s; if (cal) { A.nmeets = 0; A.cal_state = s.calendar[0] ? SRC_WAIT : SRC_OFF; } }
    A.changed = true; app_unlock(); cJSON_Delete(o);
    if (!err) { store_settings(); net_refresh(wx, cal, mu); }
    esp_err_t e = say(r, err);
    if (!err && wifi) wifi_retry();
    return e;
}
static esp_err_t post_todo(httpd_req_t *r) {
    if (!allowed(r)) return say(r, "locked");
    cJSON *o = body(r); const char *err = NULL; char t[TEXT_LEN]; const cJSON *v = cJSON_GetObjectItem(o, "remove");
    app_lock();
    if (cJSON_IsNumber(v)) { int k = v->valueint; if (k >= 0 && k < A.ntasks) { memmove(A.tasks[k], A.tasks[k + 1], (A.ntasks - k - 1) * TEXT_LEN); A.ntasks--; } }
    else if (!take(o, "add", t, sizeof t, &err) || !t[0]) { if (!err) err = "Type a to-do first."; }
    else if (A.ntasks == MAX_TASKS) err = "Six apples is all that fits. Feed one first.";
    else { strcpy(A.tasks[A.ntasks++], t); A.show_todo = true; }
    A.changed = true; plat_save_tasks(); app_unlock(); cJSON_Delete(o);
    return say(r, err);
}
static esp_err_t post_ask(httpd_req_t *r) {
    if (!allowed(r)) return say(r, "locked");
    cJSON *o = body(r); const char *err = NULL; char q[sizeof A.question];
    app_lock();
    if (!take(o, "q", q, sizeof q, &err) || !q[0]) { if (!err) err = "Type a question first."; }
    else if (A.waiting) err = "One question at a time. I'm still thinking.";
    else { strcpy(A.question, q); A.brief = false; A.waiting = true; A.answered = false; A.ask_id++; A.show_ask = true; plat_ask(); }
    app_unlock(); cJSON_Delete(o);
    return say(r, err);
}
static esp_err_t get_scan(httpd_req_t *r) {
    if (!allowed(r)) return say(r, "locked");
    static char n[12][33]; int k = wifi_scan(n, 12); cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "networks");
    for (int i = 0; i < k; i++) cJSON_AddItemToArray(a, cJSON_CreateString(n[i]));
    return json(r, o);
}
static esp_err_t post_spotify(httpd_req_t *r) {
    if (!allowed(r)) return say(r, "locked");
    cJSON *o = body(r); const cJSON *v = cJSON_GetObjectItem(o, "address");
    if (cJSON_IsString(v)) { const char *e = spotify_finish(v->valuestring); cJSON_Delete(o); return say(r, e); }
    bool fine = o; cJSON_Delete(o);
    app_lock(); bool id = A.set.spotify_id[0]; app_unlock();
    if (!fine || !id) return say(r, "Add your Spotify client ID first.");
    char *u = spotify_begin(); o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "url", u ? u : ""); free(u);
    return json(r, o);
}
void web_start(void) {
    if (!store_text("session", session, sizeof session, false) || strlen(session) != 32) { for (int i = 0; i < 4; i++) sprintf(session + i * 8, "%08x", (unsigned)esp_random()); store_text("session", session, sizeof session, true); }
    new_pin();
    httpd_handle_t h; httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 10240; c.max_uri_handlers = 10; c.lru_purge_enable = true; c.core_id = 0; c.task_priority = 3;
    ESP_ERROR_CHECK(httpd_start(&h, &c));
    const httpd_uri_t u[] = {{"/", HTTP_GET, page, NULL}, {"/api/state", HTTP_GET, get_state, NULL}, {"/api/scan", HTTP_GET, get_scan, NULL}, {"/api/pin", HTTP_POST, post_pin, NULL},
        {"/api/settings", HTTP_POST, post_settings, NULL}, {"/api/todo", HTTP_POST, post_todo, NULL}, {"/api/ask", HTTP_POST, post_ask, NULL}, {"/api/spotify", HTTP_POST, post_spotify, NULL}};
    for (size_t i = 0; i < sizeof u / sizeof *u; i++) ESP_ERROR_CHECK(httpd_register_uri_handler(h, &u[i]));
}
