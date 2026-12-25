#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "logic.h"
#define DAY 86400
#define HERALD 600                                                  // seconds before a meeting
#define DIM_AFTER 180000                                            // ms without a touch

static const struct { uint32_t bg, floor, ink; } PAGE[PAGES] = {
    [P_HELLO] = {0xCDEBFA, 0xA2D5EF, 0x4A1736}, [P_ASK] = {0xA9E3DA, 0x78C7BA, 0x4A1736}, [P_MUSIC] = {0x2B2350, 0x2B2350, 0xFFFFFF},
    [P_WEATHER] = {0xB5DEFF, 0x8CC4F2, 0x4A1736}, [P_MEET] = {0xFFB9CB, 0xF08BA6, 0x4A1736}, [P_TODO] = {0xCDBBFF, 0xAE97F0, 0x4A1736},
    [P_FOCUS] = {0x2F2C68, 0x46429A, 0xFFFFFF}, [P_GAME] = {0xBDE8C4, 0x7CC98A, 0x4A1736}, [P_OFF] = {0x43245C, 0x5E3A7D, 0xFFFFFF},
    [P_PHONE] = {0xFFD0B0, 0xF2AC80, 0x4A1736},
};
static const char *ASKS[] = {"What should I do first today?", "Brief me on my next meeting", "Do I need an umbrella today?", "Tell me an animal joke",
                             "Give me a tiny pep talk", "Teach me one fun fact", "Spell my own question"};
#define NASKS 7
#define SPELL (NASKS - 1)
#define NWHEEL 29
static const char *PETS[] = {"Hehe, that tickles", "You look nice today", "Is it lunch yet?", "Like my outfit?", "Again, again!"};
static const int16_t SLOT[MAX_TASKS][2] = {{84, 236}, {396, 236}, {60, 310}, {420, 310}, {88, 380}, {392, 380}};

static struct {
    int page; bool inside;
    int hour, meet, pick, q, wheel, apage, hist, pets, from;        // from: 1 when a briefing should go back to the meetings
    enum { LIST, SPELLING, WAIT, ANSWER } stage;
    char word[81];
    int64_t heralded, focus_end_ms; int mins, left; bool run, cheer, awake;
    uint32_t pill, hop_at, dizzy, heart, eat_at, turns[14], input, blink, second; int hop_h, eating, nturn, art_seen;
    float x, y;                                                     // where the animal is now
    struct { bool on; float x, t, up; int n; uint32_t last; struct { float x, y, v; } a[3]; } g; int best, last_score;
    bool dirty; int ask_seen; uint32_t rnd; int64_t minute; bool nudged;
    char lines[40][TEXT_WRAP_LEN]; int nlines;
} S;
#define PER 5

static uint32_t rnd(void) { S.rnd ^= S.rnd << 13; S.rnd ^= S.rnd >> 17; S.rnd ^= S.rnd << 5; return S.rnd; }
static int wrap(int v, int n) { return n ? ((v % n) + n) % n : 0; }
static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static bool since(uint32_t at, uint32_t ms) { return at && A.ms - at < ms; }
static void hop(int h) { S.hop_at = A.ms | 1; S.hop_h = h; }
static int64_t local(void) { return A.now + A.utc_off; }

void ui_init(void) {
    memset(&S, 0, sizeof S);
    S.mins = 25; S.left = 25 * 60; S.x = 240; S.y = 322; S.eating = -1; S.rnd = A.ms | 0x9E3779B1; S.input = A.ms; S.last_score = -1; S.dirty = true;
    S.page = A.wifi == WIFI_SETUP ? P_PHONE : P_HELLO;
}
static void go(int p) {
    if (S.page == P_ASK && S.stage != WAIT) S.stage = LIST;
    S.page = p; S.inside = false; S.from = 0; S.pill = A.ms | 1; S.cheer = S.awake = false; S.g.on = false; S.pets = 0; S.hour = S.hist = 0;
    if (p == P_ASK && S.stage == WAIT) S.inside = true;
    hop(26); S.dirty = true;
}
static void ask(const char *q, bool brief) {
    if (A.waiting) return;
    snprintf(A.question, sizeof A.question, "%s", q);
    A.brief = brief; A.waiting = true; A.answered = false; S.ask_seen = ++A.ask_id;
    S.page = P_ASK; S.inside = true; S.stage = WAIT; S.from = brief; S.apage = 0; S.g.on = false;
    S.nlines = text_wrap(M28, 330, q, S.lines, 3);
    hop(26); plat_ask();
}
static void ask_leave(void) {                                       // also forgets a question that is still on its way
    A.ask_id++; A.waiting = false; S.stage = LIST;
    if (S.from) { int m = S.meet; go(P_MEET); S.meet = m; }
}

// ---- meetings: only the ones that aren't over
static int meets_now(const meeting_t *m[MAX_MEETS]) {
    int n = 0;
    for (int i = 0; i < A.nmeets; i++) if (A.meets[i].end > A.now || A.meets[i].start + 300 > A.now) m[n++] = &A.meets[i];
    return n;
}
static void hm(int64_t t, char *s, size_t n) {
    int h = (int)(((t % DAY) + DAY) % DAY / 3600), m = (int)(((t % 3600) + 3600) % 3600 / 60);
    if (A.set.h12) snprintf(s, n, "%d:%02d", h % 12 ? h % 12 : 12, m); else snprintf(s, n, "%d:%02d", h, m);
}

// ---- to-dos
static void eat_done(int k) {
    if (k >= A.ntasks) return;
    if (A.nhist == MAX_HIST) { memmove(A.hist, A.hist + 1, sizeof A.hist - sizeof A.hist[0]); A.nhist--; }
    strcpy(A.hist[A.nhist++], A.tasks[k]);
    memmove(A.tasks[k], A.tasks[k + 1], (A.ntasks - k - 1) * sizeof A.tasks[0]);
    A.ntasks--; A.done++;
    S.pick = clampi(k, 0, A.ntasks ? A.ntasks - 1 : 0);
    if (!A.ntasks) S.inside = false;
    hop(26); plat_save_tasks();
}

// ---- the apple game
static void apple_new(int i, float y) { S.g.a[i].x = 110 + rnd() % 260; S.g.a[i].y = y; S.g.a[i].v = 120 + rnd() % 90; }
static void play(void) {
    S.g.on = true; S.g.x = 240; S.g.t = 20; S.g.n = 0; S.g.up = 0; S.g.last = A.ms; S.last_score = -1;
    apple_new(0, 40); apple_new(1, -60); apple_new(2, -170);
}
static void game_step(void) {
    float dt = (A.ms - S.g.last) / 1000.f; S.g.last = A.ms;
    if (dt > .06f) dt = .06f;
    S.g.t -= dt; if (S.g.up > 0) S.g.up -= dt;
    if (S.g.t <= 0) { S.last_score = S.g.n; if (S.g.n > S.best) S.best = S.g.n; S.g.on = false; hop(26); return; }
    for (int i = 0; i < 3; i++) {
        float y = S.g.a[i].y += S.g.a[i].v * dt;
        if (y > (S.g.up > 0 ? 250 : 330) && y < 420 && fabsf(S.g.a[i].x - S.g.x) < 84) { S.g.n++; apple_new(i, 40); }
        else if (y > 500) apple_new(i, 40);
    }
}

// ---- knob and finger
static bool wake(void) { bool dark = A.ms - S.input > DIM_AFTER; S.input = A.ms; S.dirty = true; return dark; }

void ui_turn(int k) {
    wake();
    if (S.g.on) { S.g.x = clampi(S.g.x + k * 42, 110, 370); return; }
    bool typing = S.page == P_ASK && S.inside && S.stage == SPELLING;
    S.turns[S.nturn++ % 13] = A.ms;
    if (!typing && !S.dizzy && S.nturn > 13 && A.ms - S.turns[S.nturn % 13] < 1300) { S.dizzy = A.ms | 1; S.nturn = 0; }
    if (S.dizzy) return;
    if (!S.inside) { go(wrap(S.page + k, PAGES)); return; }
    const meeting_t *m[MAX_MEETS];
    switch (S.page) {
    case P_ASK:
        if (S.stage == LIST) S.q = wrap(S.q + k, NASKS);
        else if (S.stage == SPELLING) S.wheel = wrap(S.wheel + k, NWHEEL);
        else if (S.stage == ANSWER) S.apage = clampi(S.apage + k, 0, (S.nlines - 1) / PER);
        break;
    case P_MUSIC: if (A.song.has) { plat_music(k > 0 ? CMD_NEXT : CMD_PREV); S.pill = A.ms | 1; } break;
    case P_WEATHER: S.hour = wrap(S.hour + k, A.nhours); break;
    case P_MEET: S.meet = wrap(S.meet + k, meets_now(m)); break;
    case P_TODO: if (S.eating < 0) S.pick = wrap(S.pick + k, A.ntasks); break;
    case P_FOCUS: if (!S.run) { S.cheer = false; S.mins = clampi((S.left < S.mins * 60 ? S.mins : S.mins + k * 5), 5, 60); S.left = S.mins * 60; } break;
    case P_OFF: S.hist = wrap(S.hist + k, A.nhist); break;
    }
}
// Is there anything on this page to turn through?
static bool something(void) {
    const meeting_t *m[MAX_MEETS];
    return S.page == P_MUSIC ? A.song.has : S.page == P_WEATHER ? A.nhours > 1 : S.page == P_MEET ? meets_now(m) > 1 : S.page == P_TODO ? A.ntasks > 0 : S.page == P_OFF ? A.nhist > 0 : true;
}
void ui_press(void) {
    wake();
    if (S.dizzy) return;
    switch (S.page) {
    case P_HELLO: case P_PHONE: ui_tap(-1, -1); return;
    case P_GAME: if (S.g.on) { S.last_score = S.g.n; if (S.g.n > S.best) S.best = S.g.n; S.g.on = false; } else play(); return;
    case P_ASK: if (S.inside && S.stage != LIST) { ask_leave(); return; } break;
    case P_OFF: if (!A.nhist) { ui_tap(-1, -1); return; } break;
    }
    if (!S.inside && !something()) return;
    S.inside = !S.inside; hop(12);
}
void ui_tap(int x, int y) {
    if (wake() || S.dizzy) return;                                  // the first tap on a dark screen only wakes it
    switch (S.page) {
    case P_HELLO: S.pets++; S.heart = A.ms | 1; hop(26); break;
    case P_ASK:
        if (!S.inside) { S.inside = true; break; }
        if (S.stage == LIST) { if (S.q == SPELL) { S.stage = SPELLING; S.word[0] = 0; S.wheel = 0; } else ask(ASKS[S.q], false); }
        else if (S.stage == SPELLING) {
            size_t n = strlen(S.word);
            if (S.wheel == 28) { if (n) ask(S.word, false); }
            else if (S.wheel == 27) { if (n) S.word[n - 1] = 0; }
            else if (n < sizeof S.word - 1) { S.word[n] = S.wheel == 26 ? ' ' : 'a' + S.wheel; S.word[n + 1] = 0; }
        } else if (S.stage == ANSWER) ask_leave();
        break;
    case P_MUSIC: if (A.song.has) { plat_music(A.song.playing ? CMD_PAUSE : CMD_PLAY); S.pill = A.ms | 1; } break;
    case P_MEET: {
        const meeting_t *m[MAX_MEETS]; int n = meets_now(m);
        if (n) { char q[200], t[8]; const meeting_t *e = m[clampi(S.meet, 0, n - 1)]; hm(e->start + A.utc_off, t, sizeof t); snprintf(q, sizeof q, "Brief me on %s at %s", e->title, t); ask(q, true); }
        else hop(26);
        break;
    }
    case P_TODO:
        if (S.eating >= 0 || !A.ntasks) { hop(12); break; }
        for (int i = 0; x >= 0 && i < A.ntasks; i++) if (hypotf(x - SLOT[i][0], y - SLOT[i][1]) < 44) S.pick = i;
        S.eating = S.pick; S.eat_at = A.ms | 1;
        break;
    case P_FOCUS:
        S.cheer = false;
        if (S.run) { S.run = false; } else { S.run = true; S.focus_end_ms = (int64_t)A.ms + S.left * 1000; }
        break;
    case P_GAME: if (S.g.on) { S.g.up = .38f; hop(80); } else play(); break;
    case P_OFF: S.awake = !S.awake; hop(26); break;
    default: hop(26);
    }
}

// ---- time
bool ui_step(void) {
    const meeting_t *m[MAX_MEETS]; int n = meets_now(m);
    bool busy = S.g.on || (S.page == P_ASK && S.inside && (S.stage == SPELLING || S.stage == WAIT));
    if (S.dizzy && A.ms - S.dizzy > 2200) { S.dizzy = 0; S.nturn = 0; S.dirty = true; }
    if (S.eating >= 0 && A.ms - S.eat_at > 300) { eat_done(S.eating); S.eating = -1; S.dirty = true; }
    if (S.g.on) game_step();
    if (S.inside && !something()) { S.inside = false; S.dirty = true; }      // it ran out: let the knob change pages again
    if (S.run) {
        S.left = (int)((S.focus_end_ms - (int64_t)A.ms + 999) / 1000);
        if (S.left <= 0) { S.run = false; S.left = S.mins * 60; if (!busy) go(P_FOCUS); S.cheer = true; S.input = A.ms; hop(40); }
    }
    A.glow = false;
    for (int i = 0; A.now && i < n; i++) {                          // the herald
        int64_t s = m[i]->start - A.now;
        if (s < -60 || s > HERALD) continue;
        A.glow = true;
        if (m[i]->start > S.heralded && !busy) { S.heralded = m[i]->start; go(P_MEET); S.meet = i; S.input = A.ms; hop(50); }
        break;
    }
    if (A.show_todo) { A.show_todo = false; if (!busy) { go(P_TODO); S.pick = A.ntasks ? A.ntasks - 1 : 0; } wake(); }
    if (A.show_ask) {                                               // a question typed on the phone
        A.show_ask = false; wake();
        S.ask_seen = A.ask_id; S.page = P_ASK; S.inside = true; S.stage = WAIT; S.from = 0; S.apage = 0; S.g.on = false;
        S.nlines = text_wrap(M28, 330, A.question, S.lines, 3); hop(26);
    }
    if (S.stage == WAIT && A.answered && S.ask_seen == A.ask_id) {
        S.stage = ANSWER; S.apage = 0; S.nlines = text_wrap(M28, 330, A.answer, S.lines, 40); wake(); hop(12);
    }
    if (A.now) {                                                    // a new day: yesterday's list is put away
        int32_t d = (int32_t)(local() / DAY);
        if (d != A.done_day) { if (A.done_day) { A.done = A.nhist = 0; S.hist = 0; if (S.page == P_OFF) S.inside = false; } A.done_day = d; plat_save_tasks(); }
    }
    if (A.wifi == WIFI_ONLINE && !S.nudged) { S.nudged = true; if (S.page == P_PHONE) { S.dirty = true; hop(40); } }
    bool dim = A.ms - S.input > DIM_AFTER && !S.g.on;
    if (A.nmeets && A.glow) dim = false;
    if (A.changed) { A.changed = false; S.dirty = true; }
    A.music_on_screen = S.page == P_MUSIC && !dim;
    A.backlight = dim ? 8 : A.set.brightness;

    // where the animal wants to stand
    float fx = 240, fy = 322;
    bool pill = since(S.pill, 4000) || (A.song.has && !A.song.playing);
    if (S.page == P_ASK && S.inside) fy = 398;
    if (S.page == P_MEET) fy = 336;
    if (S.page == P_MUSIC) fy = !A.song.has ? 396 : pill ? 432 : 476;
    if (S.page == P_PHONE) fy = 372;
    if (S.g.on) { fx = S.g.x; fy = 390; }
    float dx = fx - S.x, dy = fy - S.y; bool moving = fabsf(dx) > .5f || fabsf(dy) > .5f;
    if (moving) { S.x += dx * .35f; S.y += dy * .35f; } else { S.x = fx; S.y = fy; }

    if (A.ms - S.second >= 1000) { S.second = A.ms; if (S.page == P_MUSIC || S.run || S.page == P_PHONE || S.page == P_MEET) S.dirty = true; }
    if (A.now / 60 != S.minute) { S.minute = A.now / 60; S.dirty = true; }
    if (!S.blink || A.ms - S.blink > 4600) { S.blink = A.ms | 1; S.dirty = true; }
    static bool was; bool blinking = since(S.blink, 140);
    if (blinking != was) { was = blinking; S.dirty = true; }
    bool rain = S.page == P_WEATHER && A.nhours && A.hours[S.hour].code >= 51;
    bool draw = S.dirty || moving || S.g.on || S.dizzy || S.eating >= 0 || since(S.hop_at, 420) || since(S.heart, 900) || (!dim && (rain || (S.page == P_MUSIC && A.song.playing) || S.stage == WAIT));
    S.dirty = false;
    return draw;
}

// ---- drawing
static uint16_t ink; static int dots_n, dots_at;
static void three(const char *a, const char *b, const char *c, font_id big) { text_fit(M28, 240, 92, 330, a, ink); text_fit(big, 240, 150, 400, b, ink); text_fit(M28, 240, 190, 400, c, ink); }
static void two_lines(font_id f, const char *t, int y1, int y2, int step) {
    char l[3][TEXT_WRAP_LEN]; int n = text_wrap(f, 340, t, l, 3);
    if (n > 2) { size_t k = strlen(l[1]); if (k < TEXT_WRAP_LEN - 4) strcpy(l[1] + k, "…"); n = 2; }
    for (int i = 0; i < n; i++) text_fit(f, 240, (n > 1 ? y1 : y2) + i * step, 370, l[i], ink);
}
static bool wet(int c) { return (c >= 51 && c <= 67) || (c >= 80 && c <= 82) || c >= 95; }
static bool snowy(int c) { return (c >= 71 && c <= 77) || c == 85 || c == 86; }

void ui_draw(uint16_t *fb) {
    const meeting_t *m[MAX_MEETS]; int nm = meets_now(m); float ring = 0; char a[120], b[40];
    int p = S.page, look = p == P_ASK && S.from ? P_MEET : p; bool mouth = false, art = p == P_MUSIC && A.song.has;
    const hour_t *h = p == P_WEATHER && A.nhours ? &A.hours[clampi(S.hour, 0, A.nhours - 1)] : NULL;
    S.meet = clampi(S.meet, 0, nm ? nm - 1 : 0); S.pick = clampi(S.pick, 0, A.ntasks ? A.ntasks - 1 : 0);
    gfx_target(fb); ink = RGB(PAGE[p].ink); dots_n = PAGES; dots_at = p;

    // behind the animal
    if (art && A.cover) gfx_copy(A.cover);
    else { gfx_fill(RGB(PAGE[look].bg)); if (p != P_MUSIC) gfx_ellipse(240, 476, 250, 62, RGB(PAGE[look].floor)); else gfx_spr(spr("disc"), 240, 210); }
    if (h) {
        int c = h->code; bool clear = c <= 2;
        gfx_spr(spr(!clear ? "cloud" : h->day ? "sun" : "moon"), 86, 290);
        int fall = (A.ms / 30) % 20 - 10;
        if (c >= 95) gfx_spr(spr("bolt"), 86, 290); else if (wet(c)) gfx_spr(spr("rain"), 86, 290 + fall); else if (snowy(c)) gfx_spr(spr("snow"), 86, 290 + fall / 2);
    }
    if (p == P_TODO) for (int i = 0; i < A.ntasks; i++) if (i != S.eating) gfx_spr(spr(i == S.pick ? "apple_red" : "apple_green"), SLOT[i][0], SLOT[i][1]);
    if (p == P_OFF) gfx_spr(spr("briefcase"), 106, 381);
    if (p == P_MEET && !S.dizzy) gfx_spr(spr("sign"), 240, 226);

    // the animal
    int x = (int)lroundf(S.x), y = (int)lroundf(S.y); bool asleep = p == P_OFF && !S.awake;
    if (since(S.hop_at, 380)) y -= (int)(S.hop_h * sinf((A.ms - S.hop_at) * 3.14159f / 380));
    if (art && A.song.playing) { float t = A.ms * .0057f; x += (int)(4 * sinf(t)); y -= (int)(5 * fabsf(sinf(t))); }
    if (p == P_TODO) mouth = A.ntasks > 0;
    if (p == P_HELLO || p == P_WEATHER || p == P_PHONE) mouth = true;
    if (S.g.on) mouth = true;
    if (S.dizzy) mouth = false;
    if (p != P_TODO && p != P_MEET && p != P_MUSIC) gfx_spr(spr("tail"), x, y);
    if (p == P_MEET && !S.dizzy) gfx_spr(spr("arms"), x, y);
    static const char *belly[] = {"belly0", "belly1", "belly2", "belly3"};
    gfx_spr(spr(belly[clampi((A.done + 1) / 2, 0, 3)]), x, y);
    if (p != P_MEET || S.dizzy) gfx_spr(spr("legs"), x, y);
    gfx_spr(spr("body"), x, y);
    gfx_spr(spr(S.dizzy ? "dizzy" : asleep || since(S.blink, 140) ? "shut" : "eyes"), x + (S.dizzy ? (int)(3 * sinf(A.ms * .02f)) : 0), y);
    gfx_spr(spr(mouth ? "mouth" : "smile"), x, y);
    if (!S.dizzy) {
        if (h && h->code <= 1 && h->day) gfx_spr(spr("shades"), x, y);
        if (h && h->code >= 51) gfx_spr(spr("brolly"), x, y);
        if (p == P_MEET) gfx_spr(spr("paws"), x, y);
    }
    if ((p == P_FOCUS && S.run) || art) gfx_spr(spr("phones"), x, y);

    // in front of it
    if (S.eating >= 0 && p == P_TODO) {
        float t = (A.ms - S.eat_at) / 300.f; if (t > 1) t = 1;
        gfx_spr(spr("apple_red"), (int)(SLOT[S.eating][0] * (1 - t) + 240 * t), (int)(SLOT[S.eating][1] * (1 - t) + 376 * t - 60 * sinf(t * 3.14f)));
    }
    if (S.g.on) for (int i = 0; i < 3; i++) gfx_spr(spr("apple_red"), (int)S.g.a[i].x, (int)S.g.a[i].y);
    if (p == P_HELLO && since(S.heart, 800)) { float t = (A.ms - S.heart) / 800.f; gfx_spr(spr("heart"), 350 + (int)(14 * t), 290 - (int)(70 * t)); }
    if (asleep && !S.dizzy) { uint16_t w = RGB(0xFFFFFF); text_mid(B34, 352, 284, "z", w, 255); text_mid(B40, 382, 250, "z", w, 255); }

    // words
    if (S.dizzy) { dots_n = 0; three("Whoa…", "So dizzy", "Too fast!", B50); goto done; }
    switch (p) {
    case P_HELLO: {
        static const char *wd[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
        if (!A.now) { three("Hello!", "- : -", A.wifi == WIFI_ONLINE ? "Checking the time" : "No Wi-Fi yet", B62); break; }
        int64_t l = local(); int hr = (int)(l % DAY / 3600); hm(l, b, sizeof b);
        three(wd[(l / DAY + 3) % 7], b, S.pets ? PETS[(S.pets - 1) % 5] : hr < 5 ? "Still up?" : hr < 12 ? "Good morning!" : hr < 18 ? "Good afternoon!" : "Good evening!", B62);
        break;
    }
    case P_ASK:
        if (!S.inside) { three("Got a question?", "Ask Claude", A.set.claude_key[0] ? "Press to start" : "Add a key on your phone", B50); break; }
        if (S.stage == LIST) { dots_n = NASKS; dots_at = S.q; two_lines(B40, ASKS[S.q], 132, 154, 46); text_mid(M28, 240, 244, S.q == SPELL ? "Tap to spell" : "Tap to ask", ink, 255); }
        else if (S.stage == SPELLING) {
            static const char *names[] = {"space", "delete", "ask!"}; char l[8];
            dots_n = 0;
            size_t n = strlen(S.word); snprintf(a, sizeof a, "%s_", S.word + (n > 17 ? n - 17 : 0)); text_mid(B34, 240, 112, a, ink, 255);
            gfx_dot(240, 204, 52, RGB(0xFFF6D6), 255);
            for (int k = -2; k <= 2; k++) {
                int w = wrap(S.wheel + k, NWHEEL); snprintf(l, sizeof l, "%c", w == 26 ? '_' : w == 27 ? '<' : w == 28 ? '!' : 'a' + w);
                if (!k) text_mid(w > 25 ? B28 : B50, 240, w > 25 ? 213 : 221, w > 25 ? names[w - 26] : l, ink, 255);
                else text_mid(abs(k) > 1 ? M24 : B34, 240 + k * 62 + (k > 0 ? 28 : -28), 214, l, ink, abs(k) > 1 ? 140 : 205);
            }
        } else if (S.stage == WAIT) {
            dots_n = 0;
            for (int i = 0; i < S.nlines && i < 3; i++) text_mid(M28, 240, 112 + i * 36, S.lines[i], ink, 255);
            for (int i = 0; i < 3; i++) gfx_dot(210 + i * 30, 250 - 7 * fmaxf(0, sinf(A.ms * .007f - i)), 7, ink, 255);
        } else {
            int pages = (S.nlines + PER - 1) / PER, n = clampi(S.nlines - S.apage * PER, 0, PER), y0 = 172 - (n - 1) * 18;
            dots_n = pages > 1 ? pages : 0; dots_at = S.apage;
            for (int i = 0; i < n; i++) text_mid(M28, 240, y0 + i * 36, S.lines[S.apage * PER + i], ink, 255);
        }
        break;
    case P_MUSIC:
        if (!A.song.has) {
            uint16_t w = RGB(0xFFFFFF); const char *t = A.music_state == SRC_OFF ? "Connect Spotify" : A.music_state == SRC_ERROR ? "Can't reach Spotify" : "Nothing playing";
            text_mid(B34, 240, 120, t, w, 255); text_mid(M24, 240, 154, A.music_state == SRC_OFF ? "on your phone page" : "Play a song on your phone", w, 255);
            break;
        }
        if (A.song.len_ms) ring = 100.f * (A.song.pos_ms + (A.song.playing ? A.ms - A.song.at_ms : 0)) / A.song.len_ms;
        if (S.inside) { dots_n = 0; }
        if (since(S.pill, 4000) || !A.song.playing || S.inside) {
            uint16_t d = RGB(0x4A1736);
            gfx_round_rect(74, 222, 332, 88, 44, RGB(0xFFF6D6));
            text_fit(B28, 240, 260, 276, text_drawable(A.song.title) ? A.song.title : "Now playing", d);
            text_fit(M24, 240, 292, 270, !A.song.playing ? "Paused" : S.inside ? "Turn to skip" : text_drawable(A.song.artist) ? A.song.artist : "on Spotify", d);
        }
        break;
    case P_WEATHER:
        if (!h) { three("Weather", A.set.has_place ? A.wx_state == SRC_ERROR ? "No luck" : "Looking…" : "Where?", A.set.has_place ? A.wx_state == SRC_ERROR ? "I'll try again soon" : "One moment" : "Add your city on your phone", B50); break; }
        if (S.inside) { dots_n = A.nhours; dots_at = S.hour; }
        if (S.hour) { hm(h->at + A.utc_off, b, sizeof b); snprintf(a, sizeof a, "At %s", b); } else snprintf(a, sizeof a, "Now");
        snprintf(b, sizeof b, "%d°", h->temp); three(a, b, weather_tip(h, A.set.fahrenheit), B62);
        break;
    case P_MEET:
        if (S.inside) { dots_n = nm; dots_at = S.meet; }
        if (!nm) {
            bool off = A.cal_state == SRC_OFF, err = A.cal_state == SRC_ERROR;
            text_mid(M28, 240, 128, off ? "No calendar yet" : err ? "Can't read your" : A.cal_state == SRC_WAIT ? "Looking at your" : "All done!", ink, 255);
            text_mid(B34, 240, 166, off ? "Add it" : err || A.cal_state == SRC_WAIT ? "calendar" : "No meetings", ink, 255);
            text_mid(M24, 240, 200, off ? "on your phone" : err ? "I'll try again soon" : A.cal_state == SRC_WAIT ? "One moment" : "left today", ink, 255);
        } else {
            const meeting_t *e = m[S.meet]; int64_t s = e->start - A.now; int mins = (int)((s + 59) / 60);
            text_fit(M28, 240, 126, 280, e->title, ink); hm(e->start + A.utc_off, b, sizeof b); text_mid(B50, 240, 172, b, ink, 255);
            char w[32];
            if (s <= 0) snprintf(w, sizeof w, "now!"); else if (mins < 60) snprintf(w, sizeof w, "in %d min", mins); else snprintf(w, sizeof w, "in %d h %02d", mins / 60, mins % 60);
            snprintf(a, sizeof a, "%s, %s", e->room, w); if (!e->room[0] || text_width(M24, a) > 286) snprintf(a, sizeof a, "%s", w);
            if (s > 0 && s <= HERALD) ring = s * 100.f / HERALD;
            text_fit(M24, 240, 204, 286, a, ink);
        }
        break;
    case P_TODO: {
        int all = A.ntasks + A.done; ring = all ? 100.f * A.done / all : 0;
        if (S.inside && A.ntasks) { dots_n = A.ntasks; dots_at = S.pick; }
        if (all) snprintf(a, sizeof a, "%d of %d eaten", A.done, all); else snprintf(a, sizeof a, "To-dos");
        text_mid(M24, 240, 86, a, ink, 255);
        two_lines(B34, A.ntasks ? A.tasks[S.pick] : A.done ? "All done!" : "No to-dos", 126, 142, 38);
        if (!A.ntasks) text_mid(M28, 240, 184, A.done ? "So full" : "Add some on your phone", ink, 255);
        break;
    }
    case P_FOCUS:
        ring = S.cheer ? 100 : S.left / 36.f;
        if (S.inside) { dots_n = 12; dots_at = S.mins / 5 - 1; }
        if (S.cheer) { three("You did it!", "Break!", "Go stretch your legs", B62); break; }
        if (S.left < 60) snprintf(b, sizeof b, "%d s", S.left); else snprintf(b, sizeof b, "%d min", (S.left + 59) / 60);
        three(S.run ? "Do not disturb" : "Focus time", b, S.run ? "Shhh, working" : S.left < S.mins * 60 ? "Paused, tap to go on" : S.inside ? "Turn to set the time" : "Tap to start", B62);
        break;
    case P_GAME:
        if (S.g.on) { dots_n = 0; ring = S.g.t * 5; snprintf(b, sizeof b, "%d", S.g.n); text_mid(B40, 240, 84, b, ink, 255); break; }
        if (S.best) snprintf(a, sizeof a, "Best score %d", S.best); else snprintf(a, sizeof a, "20 seconds");
        if (S.last_score >= 0) snprintf(b, sizeof b, "You caught %d!", S.last_score); else snprintf(b, sizeof b, "Tap to play");
        three(a, "Apple catch", b, B50);
        break;
    case P_OFF:
        if (S.inside && A.nhist) { dots_n = A.nhist; dots_at = S.hist; text_mid(M28, 240, 88, "You did this:", ink, 255); two_lines(B34, A.hist[clampi(S.hist, 0, A.nhist - 1)], 130, 146, 40); break; }
        snprintf(a, sizeof a, "%d task%s done", A.done, A.done == 1 ? "" : "s");
        three(S.awake ? "Still here?" : "Good night", a, S.awake ? "Go home, silly" : A.done ? "Well done, sleep tight" : "See you tomorrow", B40);
        break;
    case P_PHONE:
        if (A.wifi == WIFI_ONLINE) {
            text_mid(M28, 240, 104, "On your phone, open", ink, 255); text_fit(B34, 240, 146, 380, A.ip, ink);
            snprintf(a, sizeof a, "Code %.3s %.3s", A.pin, A.pin + 3); text_mid(B40, 240, 194, a, ink, 255); text_mid(M24, 240, 226, "on the same Wi-Fi", ink, 255);
        } else if (A.wifi == WIFI_JOINING) three("One moment", "Wi-Fi", "Looking for a network", B50);
        else {
            text_mid(M24, 240, 76, "Join this Wi-Fi", ink, 255); text_mid(B34, 240, 112, A.ap_name, ink, 255);
            text_mid(M24, 240, 143, "with the password", ink, 255); text_mid(B34, 240, 179, A.ap_pass, ink, 255);
            text_mid(M24, 240, 210, "then open", ink, 255); text_mid(B34, 240, 245, "192.168.4.1", ink, 255);
        }
        break;
    }
done:
    gfx_ring(ring, ink == RGB(0xFFFFFF) ? RGB(0xFF9DB5) : RGB(0xC92A57));
    uint16_t dot = art && A.cover ? RGB(0xFFFFFF) : ink;
    for (int i = 0; i < dots_n; i++) {
        float t = (i - (dots_n - 1) / 2.f) * .14f; float dx = 240 + 206 * sinf(t), dy = 240 - 206 * cosf(t); bool on = i == dots_at;
        if (art && A.cover) gfx_dot(dx, dy, on ? 10 : 7, RGB(0x2B1026), 90);
        gfx_dot(dx, dy, on ? 8 : 5, dot, on ? 255 : 115);
    }
}
