// Runs the real screens on a computer with pretend data and writes one picture per state.
// usage: sim <assets.bin> <animal> <out dir> [cover.rgb565]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "ui.h"
app_t A; void app_lock(void) {} void app_unlock(void) {}
static int asks, saves, cmds[4];
void plat_ask(void) { asks++; }
void plat_music(music_cmd_t c) { cmds[c]++; if (c == CMD_PLAY || c == CMD_PAUSE) A.song.playing = c == CMD_PLAY; }
void plat_save_tasks(void) { saves++; }
static FILE *f; static uint16_t fb[SCR * SCR]; static const char *out; static int fails;
static bool rd(uint32_t off, void *b, uint32_t n) { return !fseek(f, off, SEEK_SET) && fread(b, 1, n, f) == n; }
static void run(int ms) { A.changed = true; for (; ms > 0; ms -= 33) { A.ms += 33; static int c; if ((c += 33) >= 1000 && A.now) { c -= 1000; A.now++; } if (ui_step()) ui_draw(fb); } }
static void shot(const char *n) {
    char p[300]; run(900); snprintf(p, sizeof p, "%s/%s.ppm", out, n); FILE *o = fopen(p, "wb"); fprintf(o, "P6 480 480 255\n");
    for (int i = 0; i < SCR * SCR; i++) { uint16_t v = fb[i]; uint8_t c[3] = {(v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31}; int x = i % SCR - 240, y = i / SCR - 240; if (x * x + y * y > 240 * 240) c[0] = c[1] = c[2] = 0; fwrite(c, 1, 3, o); }
    fclose(o);
}
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); fails++; } } while (0)
static void turn(int n) { for (; n; n += n > 0 ? -1 : 1) { ui_turn(n > 0 ? 1 : -1); run(200); } }
static void meet(int i, int64_t s, const char *t, const char *r) { A.meets[i].start = s; A.meets[i].end = s + 1800; strcpy(A.meets[i].title, t); strcpy(A.meets[i].room, r); }
int main(int c, char **v) {
    f = fopen(v[1], "rb"); out = v[3];
    if (!assets_open(rd) || !assets_animal(v[2])) { puts("assets are broken"); return 1; }
    CHECK(!assets_animal("dragon")); CHECK(spr("eyes"));
    if (c > 4) { A.cover = malloc(SCR * SCR * 2); FILE *g = fopen(v[4], "rb"); if (fread(A.cover, 2, SCR * SCR, g) != SCR * SCR) return 1; }
    uint16_t *cover = A.cover;
    strcpy(A.set.animal, v[2]); A.set.brightness = 80; A.ms = 5000;
    strcpy(A.ap_name, "PocketPal-4F2A"); strcpy(A.ap_pass, "apple-4821"); strcpy(A.ip, "192.168.178.42"); strcpy(A.pin, "482913");
    ui_init(); shot("00-setup");
    A.wifi = WIFI_JOINING; shot("01-joining"); A.wifi = WIFI_ONLINE; shot("02-phone");
    turn(1); shot("03-hello-no-time");
    A.now = 1798278600; A.utc_off = 3600; run(100); shot("04-hello"); ui_tap(240, 240); shot("05-pet");
    turn(1); shot("06-ask-nokey"); strcpy(A.set.claude_key, "x"); ui_press(); shot("07-asks"); turn(-1); shot("08-spell-item"); ui_tap(240, 240);
    turn(7); ui_tap(1, 1); turn(1); ui_tap(1, 1); shot("09-spelling"); turn(-9); shot("10-spell-ask"); ui_tap(1, 1); CHECK(asks == 1 && !strcmp(A.question, "hi"));
    shot("11-waiting"); strcpy(A.answer, "Hi there! Sunlight is made of every color, and the air scatters blue light the most, so blue reaches your eyes from all over the sky. Pretty neat for something you see every single day, right? Enjoy it!"); A.answered = true; A.waiting = false; shot("12-answer"); turn(1); shot("13-answer-2");
    ui_tap(1, 1); ui_press(); run(400);
    turn(1); A.music_state = SRC_OFF; shot("14-music-off"); A.music_state = SRC_OK; shot("15-music-quiet");
    A.song.has = A.song.playing = true; A.song.len_ms = 200000; A.song.pos_ms = 60000; A.song.at_ms = A.ms; strcpy(A.song.title, "Bamboo Nights (Extended Midnight Version)"); strcpy(A.song.artist, "The Dumplings"); turn(-1); turn(1); shot("16-music");
    run(4000); shot("17-music-art"); ui_tap(1, 1); CHECK(cmds[CMD_PAUSE] == 1); shot("18-music-paused"); ui_tap(1, 1); ui_press(); turn(1); CHECK(cmds[CMD_NEXT] == 1); shot("19-music-inside"); A.cover = NULL; shot("20-music-noart"); A.cover = cover; ui_press();
    turn(1); shot("21-weather-none"); A.set.has_place = true; A.nhours = 4; int code[] = {0, 3, 63, 73};
    for (int i = 0; i < 4; i++) A.hours[i] = (hour_t){A.now + i * 10800, 14 - i * 5, code[i], i < 3};
    shot("22-weather-sun"); ui_press(); turn(1); shot("23-weather-cloud"); turn(1); shot("24-weather-rain"); turn(1); shot("25-weather-snow"); ui_press();
    turn(1); shot("26-meet-off"); A.cal_state = SRC_OK; shot("27-meet-none");
    meet(0, A.now + 3 * 3600, "Quarterly design review with everyone", "Blue room"); meet(1, A.now + 5 * 3600, "Chat with Sam", "Phone"); A.nmeets = 2; run(100); shot("28-meet"); ui_press(); turn(1); shot("29-meet-2");
    ui_tap(1, 1); CHECK(asks == 2 && A.brief); shot("30-brief-wait"); strcpy(A.answer, "Monthly catch-up\nSam is back from leave\nAsk about the desk"); A.answered = true; A.waiting = false; shot("31-brief"); ui_tap(1, 1); shot("32-back");
    turn(1); shot("33-todo-empty"); A.ntasks = 3; strcpy(A.tasks[0], "Send the invoice"); strcpy(A.tasks[1], "Reply to Sam about the new desk and the window"); strcpy(A.tasks[2], "Print the slides"); shot("34-todo");
    ui_tap(396, 236); run(150); shot("35-todo-ate"); CHECK(A.ntasks == 2 && A.done == 1 && !strcmp(A.hist[0], "Reply to Sam about the new desk and the window"));
    ui_tap(-1, -1); run(400); ui_tap(-1, -1); run(400); CHECK(A.ntasks == 0 && A.done == 3); shot("36-todo-full"); ui_press();
    turn(1); shot("37-focus"); ui_press(); turn(2); shot("38-focus-set"); ui_press(); ui_tap(1, 1); run(61000); shot("39-focus-run"); ui_tap(1, 1); shot("40-focus-pause"); ui_tap(1, 1); run(36 * 60000); shot("41-focus-done"); CHECK(A.backlight == 80);
    turn(1); shot("42-game"); ui_press(); run(1500); turn(1); shot("43-game-on"); run(21000); shot("44-game-over");
    turn(1); shot("45-off"); ui_press(); shot("46-off-list"); ui_press(); ui_tap(1, 1); shot("47-off-awake");
    A.meets[0].start = A.now + 605; A.meets[0].end = A.now + 2400; run(200); shot("48-before"); run(8000); shot("49-herald"); CHECK(A.glow);
    A.now = A.meets[0].start + 5; shot("50-meet-now"); A.nmeets = 0; run(200); turn(-4);
    for (int i = 0; i < 16; i++) { ui_turn(1); run(66); } shot("51-dizzy"); run(3000); shot("52-after-dizzy");
    run(200000); CHECK(A.backlight == 8 && !A.glow); ui_tap(1, 1); run(100); CHECK(A.backlight == 80);
    A.done = 2; A.nhist = 2; A.now += 86400; run(100); CHECK(A.done == 0 && A.nhist == 0);
    printf("%d checks failed\n", fails); return fails > 0;
}
