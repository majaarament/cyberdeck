// Weather (Open-Meteo), calendar (a private iCal address), Spotify and Claude.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "device.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "logic.h"
#include "mbedtls/base64.h"
#include "mbedtls/sha256.h"
#include "rom/tjpgd.h"
static const char *TAG = "net";
static TaskHandle_t poll_h, ask_h;
static volatile bool want_wx, want_cal, want_music;
static volatile int cmd = -1;
static char access_token[700]; static int64_t token_until;
static char verifier[65];
#define REDIRECT "http://127.0.0.1:8888/callback"

static int64_t up(void) { return esp_timer_get_time() / 1000000; }
void net_refresh(bool w, bool c, bool m) { want_wx |= w; want_cal |= c; want_music |= m; if (poll_h) xTaskNotifyGive(poll_h); }
void plat_music(music_cmd_t c) {
    cmd = c;
    if (c == CMD_PLAY || c == CMD_PAUSE) { if (A.song.playing) A.song.pos_ms += A.ms - A.song.at_ms; A.song.at_ms = A.ms; A.song.playing = c == CMD_PLAY; }
    if (poll_h) xTaskNotifyGive(poll_h);
}
void plat_ask(void) { if (ask_h) xTaskNotifyGive(ask_h); }

#ifdef CONFIG_POCKET_NO_BOARD
const char *bench_url(const char *u);            // the test sends every request to a stand-in
#else
#define bench_url(u) (u)
#endif
// ---- one web request
typedef struct { char *buf; size_t len, cap, max; ics_t *ics; size_t fed; int retry_after; } sink_t;
static esp_err_t on_http(esp_http_client_event_t *e) {
    sink_t *s = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key, "Retry-After")) s->retry_after = atoi(e->header_value);
    if (e->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
    int st = esp_http_client_get_status_code(e->client);
    if (st >= 300 && st < 400) return ESP_OK;
    if (s->ics) { if (st == 200) { ics_feed(s->ics, e->data, e->data_len); s->fed += e->data_len; } return ESP_OK; }
    if (s->len + e->data_len + 1 > s->cap) {
        size_t want = s->cap * 2 > s->max ? s->max : s->cap * 2;
        char *b = s->len + e->data_len + 1 > want ? NULL : heap_caps_realloc(s->buf, want, MALLOC_CAP_SPIRAM);
        if (!b) return ESP_FAIL;
        s->buf = b; s->cap = want;
    }
    memcpy(s->buf + s->len, e->data, e->data_len); s->len += e->data_len; s->buf[s->len] = 0;
    return ESP_OK;
}
// Returns the status, or -1. auth is a complete "Bearer ..." header or NULL.
static int http(esp_http_client_method_t how, const char *url, const char *auth, const char *type, const char *body, sink_t *s, bool follow) {
    esp_http_client_config_t c = {.url = bench_url(url), .method = how, .event_handler = on_http, .user_data = s, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000, .buffer_size = 4096, .buffer_size_tx = 2048, .disable_auto_redirect = !follow, .max_redirection_count = 4, .user_agent = "pocket-pal/1.0"};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return -1;
    if (auth) esp_http_client_set_header(h, "Authorization", auth);
    if (type) esp_http_client_set_header(h, "Content-Type", type);
    if (body) esp_http_client_set_post_field(h, body, strlen(body));
    else if (how != HTTP_METHOD_GET) esp_http_client_set_header(h, "Content-Length", "0");
    esp_err_t e = esp_http_client_perform(h);
    int st = e == ESP_OK ? esp_http_client_get_status_code(h) : -1;
    if (e != ESP_OK) ESP_LOGW(TAG, "request failed: %s", esp_err_to_name(e));     // never logs the address: it can hold a secret
    esp_http_client_cleanup(h);
    return st;
}
static bool sink(sink_t *s, size_t max) { size_t cap = max < 16384 ? max : 16384; *s = (sink_t){.buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM), .cap = cap, .max = max}; if (s->buf) s->buf[0] = 0; return s->buf; }

// ---- weather
static bool do_weather(void) {
    char url[420], city[48], name[48], enc[150]; float lat, lon; sink_t s; bool ok = false;
    app_lock(); bool has = A.set.has_place, f = A.set.fahrenheit; strcpy(city, A.set.city); lat = A.set.lat; lon = A.set.lon; app_unlock();
    if (!city[0]) { app_lock(); A.wx_state = SRC_OFF; app_unlock(); return true; }
    if (!sink(&s, 16384)) return false;
    if (!has) {
        url_encode(city, enc, sizeof enc);
        snprintf(url, sizeof url, "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=en&format=json", enc);
        if (http(HTTP_METHOD_GET, url, NULL, NULL, NULL, &s, true) == 200 && place_parse(s.buf, &lat, &lon, name, sizeof name)) {
            app_lock(); if (!strcmp(city, A.set.city)) { A.set.lat = lat; A.set.lon = lon; A.set.has_place = has = true; strcpy(A.set.city, name); } app_unlock();
            store_settings();
        }
        s.len = 0;
    }
    if (has) {
        snprintf(url, sizeof url, "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,weather_code,is_day&hourly=temperature_2m,weather_code,is_day"
                 "&forecast_hours=13&timezone=auto&timeformat=unixtime%s", lat, lon, f ? "&temperature_unit=fahrenheit" : "");
        if (http(HTTP_METHOD_GET, url, NULL, NULL, NULL, &s, true) == 200) {
            app_lock(); int32_t was = A.utc_off; ok = weather_parse(s.buf, &A); bool moved = A.utc_off != was; app_unlock();
            if (ok && moved) { store_settings(); want_cal = true; }
        }
    }
    free(s.buf);
    app_lock(); A.wx_state = ok ? SRC_OK : SRC_ERROR; A.changed = true; app_unlock();
    return ok;
}
// ---- calendar
static bool do_calendar(void) {
    char url[sizeof A.set.calendar]; static meeting_t m[MAX_MEETS]; bool valid = false; int n = 0;
    app_lock(); strcpy(url, A.set.calendar); int64_t now = A.now; int32_t off = A.utc_off; app_unlock();
    if (!url[0]) { app_lock(); A.cal_state = SRC_OFF; A.nmeets = 0; app_unlock(); return true; }
    if (!now) return false;
    int64_t end = (now + off) / 86400 * 86400 + 86400 - off;                          // until midnight at home
    sink_t s = {.ics = ics_new(now, end, off)};
    if (!s.ics) return false;
    int st = http(HTTP_METHOD_GET, url, NULL, NULL, NULL, &s, true);
    n = ics_finish(s.ics, m, MAX_MEETS, &valid);
    bool ok = st == 200 && valid;
    ESP_LOGI(TAG, "calendar: status %d, %u bytes, %d meetings", st, (unsigned)s.fed, n);
    app_lock();
    if (ok) { memcpy(A.meets, m, sizeof m); A.nmeets = n; }
    A.cal_state = ok ? SRC_OK : A.nmeets ? SRC_OK : SRC_ERROR; A.changed = true; app_unlock();
    return ok;
}

// ---- cover art
typedef struct { const uint8_t *d; size_t n, at; uint16_t *out; int w, h; } jpg_t;
static UINT jpg_in(JDEC *j, BYTE *b, UINT n) { jpg_t *p = j->device; if (n > p->n - p->at) n = p->n - p->at; if (b) memcpy(b, p->d + p->at, n); p->at += n; return n; }
static UINT jpg_out(JDEC *j, void *bmp, JRECT *r) {
    jpg_t *p = j->device; const uint8_t *s = bmp;
    for (int y = r->top; y <= r->bottom; y++) for (int x = r->left; x <= r->right; x++, s += 3) if (x < p->w && y < p->h) p->out[y * p->w + x] = (s[0] >> 3) << 11 | (s[1] >> 2) << 5 | s[2] >> 3;
    return 1;
}
static uint16_t *cover_make(const uint8_t *d, size_t n) {
    jpg_t p = {.d = d, .n = n}; JDEC j; void *pool = malloc(4096); uint16_t *big = NULL, *out = NULL;
    if (pool && jd_prepare(&j, jpg_in, pool, 4096, &p) == JDR_OK && j.width >= 64 && j.width <= 1000 && j.height >= 64 && j.height <= 1000) {
        p.w = j.width; p.h = j.height; p.out = big = heap_caps_malloc(p.w * p.h * 2, MALLOC_CAP_SPIRAM);
        if (big && jd_decomp(&j, jpg_out, 0) == JDR_OK) out = heap_caps_malloc(COVER_PX * COVER_PX * 2, MALLOC_CAP_SPIRAM);
    }
    if (out) {                                                                          // smooth resize of the middle square
        int side = p.w < p.h ? p.w : p.h, ox = (p.w - side) / 2, oy = (p.h - side) / 2;
        for (int y = 0; y < COVER_PX; y++) {
            int fy = (int)((int64_t)y * (side - 1) * 256 / (COVER_PX - 1)), y0 = fy >> 8, vy = fy & 255, y1 = y0 + (y0 + 1 < side);
            for (int x = 0; x < COVER_PX; x++) {
                int fx = (int)((int64_t)x * (side - 1) * 256 / (COVER_PX - 1)), x0 = fx >> 8, vx = fx & 255, x1 = x0 + (x0 + 1 < side);
                uint16_t a = big[(oy + y0) * p.w + ox + x0], b = big[(oy + y0) * p.w + ox + x1], c = big[(oy + y1) * p.w + ox + x0], e = big[(oy + y1) * p.w + ox + x1];
#define CH(sh, m) ((((a >> sh & m) * (256 - vx) + (b >> sh & m) * vx) * (256 - vy) + ((c >> sh & m) * (256 - vx) + (e >> sh & m) * vx) * vy + 32768) >> 16)
                out[y * COVER_PX + x] = CH(11, 31) << 11 | CH(5, 63) << 5 | CH(0, 31);
            }
        }
    }
    free(big); free(pool);
    return out;
}
static bool do_cover(const char *url) {
    sink_t s; uint16_t *c = NULL;
    if (strncmp(url, "https://", 8) || !sink(&s, 700000)) return false;
    if (http(HTTP_METHOD_GET, url, NULL, NULL, NULL, &s, true) == 200) c = cover_make((uint8_t *)s.buf, s.len);
    free(s.buf);
    app_lock(); uint16_t *old = A.cover; A.cover = c; A.changed = true; app_unlock(); free(old);
    return c;
}

// ---- Spotify
static bool token_post(const char *form) {
    sink_t s; bool ok = false; static char refresh[sizeof A.set.spotify_refresh]; int sec = 3600;
    if (!sink(&s, 8192)) return false;
    refresh[0] = 0;
    int st = http(HTTP_METHOD_POST, "https://accounts.spotify.com/api/token", NULL, "application/x-www-form-urlencoded", form, &s, false);
    app_lock();
    if (st == 200 && token_parse(s.buf, access_token, sizeof access_token, refresh, sizeof refresh, &sec)) {
        ok = true; token_until = up() + sec - 120;
        if (refresh[0]) strcpy(A.set.spotify_refresh, refresh);
    } else if (st == 400 && strstr(s.buf, "invalid_grant")) A.set.spotify_refresh[0] = 0;   // signed out on Spotify's side
    app_unlock();
    if (st == 400 || refresh[0]) store_settings();
    memset(s.buf, 0, s.cap); free(s.buf);
    return ok;
}
static bool token_ready(void) {
    static char form[1500], r[900], id[100];
    if (access_token[0] && up() < token_until) return true;
    app_lock(); url_encode(A.set.spotify_refresh, r, sizeof r); url_encode(A.set.spotify_id, id, sizeof id); app_unlock();
    if (!r[0] || !id[0]) return false;
    snprintf(form, sizeof form, "grant_type=refresh_token&refresh_token=%s&client_id=%s", r, id);
    return token_post(form);
}
char *spotify_begin(void) {
    static const char *abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"; uint8_t sum[32]; char ch[50], id[100], *u = malloc(700); size_t n;
    for (int i = 0; i < 64; i++) verifier[i] = abc[esp_random() % 62];
    mbedtls_sha256((uint8_t *)verifier, 64, sum, 0); mbedtls_base64_encode((uint8_t *)ch, sizeof ch, &n, sum, 32);
    for (char *p = ch; *p; p++) if (*p == '+') *p = '-'; else if (*p == '/') *p = '_'; else if (*p == '=') { *p = 0; break; }
    app_lock(); url_encode(A.set.spotify_id, id, sizeof id); app_unlock();
    if (u) snprintf(u, 700, "https://accounts.spotify.com/authorize?response_type=code&client_id=%s&scope=user-read-currently-playing%%20user-modify-playback-state"
                    "&redirect_uri=http%%3A%%2F%%2F127.0.0.1%%3A8888%%2Fcallback&code_challenge_method=S256&code_challenge=%s", id, ch);
    return u;
}
const char *spotify_finish(const char *address) {
    static char form[1800], id[100]; const char *c = strstr(address, "code=");
    if (!c) return strstr(address, "error=") ? "Spotify said no. Start again and choose Agree." : "That address has no code in it. Copy the whole address of the page that didn't open.";
    if (!verifier[0]) return "Start again with Connect Spotify.";
    app_lock(); url_encode(A.set.spotify_id, id, sizeof id); app_unlock();
    snprintf(form, sizeof form, "grant_type=authorization_code&code=%.*s&redirect_uri=http%%3A%%2F%%2F127.0.0.1%%3A8888%%2Fcallback&client_id=%s&code_verifier=%s", (int)strcspn(c + 5, "&# \n"), c + 5, id, verifier);
    if (!token_post(form)) return "Spotify didn't accept that. The code only works once and for a few minutes, so start again.";
    verifier[0] = 0; net_refresh(false, false, true);
    return NULL;
}
static int do_spotify(void) {                                                           // returns seconds until the next look
    static char auth[720]; static char art[200]; static track_t t; sink_t s;
    app_lock(); bool on = A.set.spotify_refresh[0] && A.set.spotify_id[0], seen = A.music_on_screen; app_unlock();
    if (!on) { app_lock(); if (A.music_state != SRC_OFF) A.changed = true; A.music_state = SRC_OFF; A.song.has = false; app_unlock(); access_token[0] = 0; cmd = -1; return 3600; }
    if (!token_ready()) { app_lock(); A.music_state = SRC_ERROR; A.changed = true; app_unlock(); return 30; }
    app_lock(); snprintf(auth, sizeof auth, "Bearer %s", access_token); app_unlock();
    if (!sink(&s, 65536)) return 30;
    int c = cmd; cmd = -1;
    if (c >= 0) {
        static const char *path[] = {"play", "pause", "next", "previous"}; char url[80];
        snprintf(url, sizeof url, "https://api.spotify.com/v1/me/player/%s", path[c]);
        int st = http(c < 2 ? HTTP_METHOD_PUT : HTTP_METHOD_POST, url, auth, NULL, NULL, &s, false);
        if (st >= 400) ESP_LOGW(TAG, "spotify %s: %d", path[c], st);
        s.len = 0; vTaskDelay(pdMS_TO_TICKS(500));                                      // the new song needs a moment to show up
    }
    int st = http(HTTP_METHOD_GET, "https://api.spotify.com/v1/me/player/currently-playing?additional_types=track,episode", auth, NULL, NULL, &s, false), wait = seen ? 4 : 30;
    bool ok = st == 204 || (st == 200 && track_parse(s.buf, &t));
    free(s.buf);
    if (st == 204) memset(&t, 0, sizeof t);
    if (st == 401) { access_token[0] = 0; wait = 1; }
    if (st == 429) wait = s.retry_after > 0 ? s.retry_after + 1 : 60;
    if (ok && cmd < 0) {
        app_lock();
        bool fresh = strcmp(A.song.title, t.title) || A.song.playing != t.playing || A.song.has != t.has || A.music_state != SRC_OK;
        A.music_state = SRC_OK; A.song.has = t.has; A.song.playing = t.playing; strcpy(A.song.title, t.title); strcpy(A.song.artist, t.artist);
        A.song.pos_ms = t.pos_ms; A.song.len_ms = t.len_ms; A.song.at_ms = (uint32_t)(esp_timer_get_time() / 1000); A.changed |= fresh;
        app_unlock();
        if (seen && strcmp(art, t.art)) {
            if (t.art[0]) do_cover(t.art); else { app_lock(); uint16_t *o = A.cover; A.cover = NULL; app_unlock(); free(o); }
            strcpy(art, t.art);
        }
        int left = t.playing ? (int)(t.len_ms - t.pos_ms) / 1000 + 1 : wait; if (seen && left > 0 && left < wait) wait = left;
    } else if (!ok && st != 401) { app_lock(); if (!A.song.has) A.music_state = SRC_ERROR; A.changed = true; app_unlock(); }
    return wait;
}
static void poll_task(void *arg) {
    int64_t wx = 0, cal = 0, mu = 0; bool was = false;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
        app_lock(); bool on = A.wifi == WIFI_ONLINE, seen = A.music_on_screen; app_unlock();
        if (!on) continue;
        if (want_music || cmd >= 0 || (seen && !was) || up() >= mu) { want_music = false; mu = up() + do_spotify(); }
        was = seen;
        if (want_wx || up() >= wx) { want_wx = false; wx = up() + (do_weather() ? 900 : 60); }
        if (want_cal || up() >= cal) { want_cal = false; bool good = do_calendar(); app_lock(); bool clock = A.now; app_unlock(); cal = up() + (good ? 300 : clock ? 30 : 2); }
    }
}

// ---- Claude
static void ask_task(void *arg) {
    static char out[sizeof A.answer], key[sizeof A.set.claude_key]; 
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        app_lock(); int id = A.ask_id; bool go = A.waiting; char *body = go ? claude_request(&A) : NULL; strcpy(key, A.set.claude_key);
        bool on = A.wifi == WIFI_ONLINE, fall = !strstr(A.set.claude_model, "haiku"); app_unlock();
        if (!go) continue;
        bool ok = false; sink_t s = {0};
        if (!key[0]) strcpy(out, "I need a Claude key first. Add one on your phone.");
        else if (!on || !body || !sink(&s, 131072)) claude_reply(-1, NULL, out, sizeof out);
        else {
            esp_http_client_config_t c = {.url = bench_url("https://api.anthropic.com/v1/messages"), .method = HTTP_METHOD_POST, .event_handler = on_http, .user_data = &s,
                .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 90000, .buffer_size = 4096, .buffer_size_tx = 2048, .disable_auto_redirect = true};
            esp_http_client_handle_t h = esp_http_client_init(&c);
            esp_http_client_set_header(h, "Content-Type", "application/json"); esp_http_client_set_header(h, "x-api-key", key);
            esp_http_client_set_header(h, "anthropic-version", "2026-10-21");
            if (fall) esp_http_client_set_header(h, "anthropic-beta", "server-side-fallback-2026-07-01");
            esp_http_client_set_post_field(h, body, strlen(body));
            esp_err_t e = esp_http_client_perform(h); int st = e == ESP_OK ? esp_http_client_get_status_code(h) : -1;
            esp_http_client_cleanup(h);
            ESP_LOGI(TAG, "claude: status %d", st);
            ok = claude_reply(st, s.buf, out, sizeof out);
        }
        free(s.buf); free(body);
        app_lock();
        if (A.waiting && A.ask_id == id) {
            strcpy(A.answer, out); A.answer_err = !ok; A.answered = true; A.waiting = false; A.changed = true;
            if (ok) {
                if (A.nchat == 3) { memmove(A.chat[0], A.chat[1], 2 * sizeof A.chat[0]); A.nchat = 2; }
                strcpy(A.chat[A.nchat][0], A.question); snprintf(A.chat[A.nchat++][1], sizeof A.chat[0][1], "%s", out);
            }
        }
        app_unlock();
    }
}
void net_start(void) {
    esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&c);
    app_lock(); A.wx_state = A.set.city[0] ? SRC_WAIT : SRC_OFF; A.cal_state = A.set.calendar[0] ? SRC_WAIT : SRC_OFF; A.music_state = A.set.spotify_refresh[0] ? SRC_WAIT : SRC_OFF; app_unlock();
    xTaskCreatePinnedToCore(poll_task, "poll", 12288, NULL, 3, &poll_h, 0);
    xTaskCreatePinnedToCore(ask_task, "ask", 10240, NULL, 4, &ask_h, 0);
}
