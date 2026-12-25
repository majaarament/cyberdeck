#include "gfx.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define big_alloc(n) heap_caps_malloc(n, MALLOC_CAP_SPIRAM)
#else
#define big_alloc(n) malloc(n)
#endif

typedef struct { char name[24]; int16_t x, y; uint16_t w, h; uint32_t off, size; } entry_t;
typedef struct { uint32_t code; int16_t adv; int8_t left, top; uint8_t w, h; uint16_t pad; uint32_t off; } glyph_t;
typedef struct { uint16_t n, size; const glyph_t *g; const uint8_t *data; } fnt_t;
typedef struct { char name[24]; sprite_t s; } slot_t;

static entry_t *dir;
static uint32_t ndir;
static asset_read_fn rd;
static slot_t shared[16], animal[24];
static int nshared, nanimal;
static fnt_t fonts[FONTS];
static uint16_t *fb;

static void *load(const entry_t *e) {
    void *p = big_alloc(e->size);
    if (p && !rd(e->off, p, e->size)) { free(p); p = NULL; }
    return p;
}
static void fill_slot(slot_t *s, const entry_t *e, const char *name, void *p) {
    snprintf(s->name, sizeof s->name, "%s", name);
    s->s = (sprite_t){e->x, e->y, e->w, e->h, p, (uint8_t *)p + e->w * e->h * 2};
}
bool assets_open(asset_read_fn read) {
    static const char *fn[FONTS] = {"m24", "m28", "b28", "b34", "b40", "b50", "b62"};
    struct { char magic[4]; uint32_t n; } h;
    rd = read;
    if (!rd(0, &h, 8) || memcmp(h.magic, "PPA1", 4) || h.n > 500) return false;
    if (!(dir = big_alloc(h.n * sizeof *dir)) || !rd(8, dir, h.n * sizeof *dir)) return false;
    ndir = h.n;
    int got = 0;
    for (uint32_t i = 0; i < ndir; i++) {
        entry_t *e = &dir[i];
        e->name[23] = 0;
        if (strchr(e->name, '/')) continue;
        void *p = load(e);
        if (!p) return false;
        if (e->w) { if (nshared < 16) fill_slot(&shared[nshared++], e, e->name, p); continue; }
        for (int f = 0; f < FONTS; f++) if (!strcmp(fn[f], e->name)) {
            uint16_t *u = p;
            fonts[f] = (fnt_t){u[0], u[1], (glyph_t *)(u + 2), (uint8_t *)(u + 2) + u[0] * sizeof(glyph_t)};
            got++;
        }
    }
    return got == FONTS;
}
bool assets_animal(const char *name) {
    slot_t fresh[24]; int n = 0; size_t len = strlen(name); bool ok = len > 0;
    for (uint32_t i = 0; i < ndir && n < 24; i++) {
        if (strncmp(dir[i].name, name, len) || dir[i].name[len] != '/') continue;
        void *p = load(&dir[i]);
        if (!p) { ok = false; break; }
        fill_slot(&fresh[n++], &dir[i], dir[i].name + len + 1, p);
    }
    if (!ok || !n) { while (n) free((void *)fresh[--n].s.px); return false; }
    while (nanimal) free((void *)animal[--nanimal].s.px);
    memcpy(animal, fresh, sizeof fresh); nanimal = n;
    return true;
}
int assets_animal_names(char out[][16], int max) {
    int n = 0;
    for (uint32_t i = 0; i < ndir; i++) {
        char *s = strchr(dir[i].name, '/');
        if (!s || strcmp(s, "/body") || n >= max || s - dir[i].name > 15) continue;
        snprintf(out[n++], 16, "%.*s", (int)(s - dir[i].name), dir[i].name);
    }
    return n;
}
const sprite_t *spr(const char *name) {
    for (int i = 0; i < nanimal; i++) if (!strcmp(animal[i].name, name)) return &animal[i].s;
    for (int i = 0; i < nshared; i++) if (!strcmp(shared[i].name, name)) return &shared[i].s;
    return NULL;
}

void gfx_target(uint16_t *t) { fb = t; }
static inline uint16_t mix(uint16_t bg, uint16_t fg, int a) {      // a: 0..255
    uint32_t k = (a + 4) >> 3, b = (bg | (uint32_t)bg << 16) & 0x07E0F81F, f = (fg | (uint32_t)fg << 16) & 0x07E0F81F;
    b = (b + (((f - b) * k) >> 5)) & 0x07E0F81F;
    return b | b >> 16;
}
static inline void put(int x, int y, uint16_t c, float cover) {
    if (cover <= 0 || (unsigned)x >= SCR || (unsigned)y >= SCR) return;
    uint16_t *p = fb + y * SCR + x;
    *p = cover >= 1 ? c : mix(*p, c, (int)(cover * 255));
}
static void span(int x0, int x1, int y, uint16_t c) {              // x1 not included
    if ((unsigned)y >= SCR) return;
    if (x0 < 0) x0 = 0;
    if (x1 > SCR) x1 = SCR;
    for (uint16_t *p = fb + y * SCR + x0, *e = fb + y * SCR + x1; p < e; p++) *p = c;
}
void gfx_fill(uint16_t c) {
    uint32_t v = c | (uint32_t)c << 16, *p = (uint32_t *)fb;
    for (int i = 0; i < SCR * SCR / 2; i++) p[i] = v;
}
void gfx_copy(const uint16_t *img) { memcpy(fb, img, SCR * SCR * 2); }
void gfx_ellipse(float cx, float cy, float rx, float ry, uint16_t c) {
    for (int y = (int)(cy - ry); y <= cy + ry && y < SCR; y++) {
        float d = (y + .5f - cy) / ry;
        if (y < 0 || d * d >= 1) continue;
        float w = rx * sqrtf(1 - d * d), l = cx - w, r = cx + w;
        int a = (int)ceilf(l), b = (int)floorf(r);
        put(a - 1, y, c, a - l); span(a, b, y, c); put(b, y, c, r - b);
    }
}
void gfx_dot(float cx, float cy, float r, uint16_t c, int alpha) {
    for (int y = (int)(cy - r - 1); y <= cy + r + 1; y++)
        for (int x = (int)(cx - r - 1); x <= cx + r + 1; x++) {
            float d = r + .5f - hypotf(x + .5f - cx, y + .5f - cy);
            put(x, y, c, (d > 1 ? 1 : d) * alpha / 255.f);
        }
}
void gfx_round_rect(int x, int y, int w, int h, int r, uint16_t c) {
    for (int j = 0; j < h; j++) {
        float dy = j < r ? r - j - .5f : j >= h - r ? j - (h - r) + .5f : 0;
        float in = dy ? r - sqrtf(r * r - dy * dy) : 0;
        int a = (int)ceilf(in);
        span(x + a, x + w - a, y + j, c);
        put(x + a - 1, y + j, c, a - in); put(x + w - a, y + j, c, a - in);
    }
}
void gfx_ring(float pc, uint16_t c) {
    if (pc <= 0) return;
    float end = (pc > 100 ? 100 : pc) * 2 * (float)M_PI / 100, r0 = 225.5f, r1 = 236.5f, mid = 231, half = 5.5f;
    for (int y = 2; y < SCR - 2; y++) {
        float dy = y + .5f - 240, o = r1 * r1 + 500 - dy * dy, i = r0 * r0 - 500 - dy * dy;
        if (o <= 0) continue;
        int xo = (int)sqrtf(o), xi = i > 0 ? (int)sqrtf(i) : 0;
        for (int side = 0; side < 2; side++)
            for (int k = xi; k <= xo; k++) {
                int x = side ? 239 - k : 240 + k;
                float dx = x + .5f - 240, d = hypotf(dx, dy), t = atan2f(dx, -dy);
                float cov = half + .5f - fabsf(d - mid);
                if (cov <= 0) continue;
                if (t < 0) t += 2 * (float)M_PI;
                if (t > end) {                                      // round ends
                    float e1 = hypotf(dx, dy + mid), e2 = hypotf(dx - mid * sinf(end), dy + mid * cosf(end));
                    cov = half + .5f - (e1 < e2 ? e1 : e2);
                }
                put(x, y, c, cov);
            }
    }
}
void gfx_spr(const sprite_t *s, int x, int y) {
    if (!s) return;
    x += s->x; y += s->y;
    int x0 = x < 0 ? -x : 0, y0 = y < 0 ? -y : 0, x1 = x + s->w > SCR ? SCR - x : s->w, y1 = y + s->h > SCR ? SCR - y : s->h;
    for (int j = y0; j < y1; j++) {
        const uint16_t *p = s->px + j * s->w; const uint8_t *a = s->a + j * s->w; uint16_t *d = fb + (y + j) * SCR + x;
        for (int i = x0; i < x1; i++) { int v = a[i]; if (v > 250) d[i] = p[i]; else if (v > 3) d[i] = mix(d[i], p[i], v); }
    }
}

static uint32_t utf8(const char **t) {
    const uint8_t *s = (const uint8_t *)*t; uint32_t c = *s; int n = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (n) c &= 0x3F >> n;
    s++;
    while (n-- && (*s & 0xC0) == 0x80) c = c << 6 | (*s++ & 0x3F);
    *t = (const char *)s;
    return c;
}
static const glyph_t *find(const fnt_t *f, uint32_t c) {
    int a = 0, b = f->n - 1;
    while (a <= b) { int m = (a + b) / 2; if (f->g[m].code == c) return &f->g[m]; if (f->g[m].code < c) a = m + 1; else b = m - 1; }
    return NULL;
}
bool text_drawable(const char *t) {
    int ok = 0, bad = 0;
    while (*t) { uint32_t c = utf8(&t); if (c > 32) { if (find(&fonts[M28], c)) ok++; else bad++; } }
    return ok > bad;
}
static int width16(const fnt_t *f, const char *t, const char *end) {
    int w = 0;
    while (*t && t < end) { const glyph_t *g = find(f, utf8(&t)); if (g) w += g->adv; }
    return w;
}
int text_width(font_id f, const char *t) { return width16(&fonts[f], t, t + strlen(t)) / 16; }
void text_mid(font_id id, int x, int y, const char *t, uint16_t c, int alpha) {
    const fnt_t *f = &fonts[id];
    int pen = x * 16 - width16(f, t, t + strlen(t)) / 2;
    while (*t) {
        const glyph_t *g = find(f, utf8(&t));
        if (!g) continue;
        const uint8_t *a = f->data + g->off; int gx = (pen + 8) / 16 + g->left, gy = y + g->top;
        for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) {
            int v = *a++ * alpha / 255, px = gx + i, py = gy + j;
            if (v > 3 && (unsigned)px < SCR && (unsigned)py < SCR) { uint16_t *d = fb + py * SCR + px; *d = v > 250 ? c : mix(*d, c, v); }
        }
        pen += g->adv;
    }
}
void text_fit(font_id f, int x, int y, int maxw, const char *t, uint16_t c) {
    char s[200];
    snprintf(s, sizeof s, "%s", t);
    size_t n = strlen(s);
    if (text_width(f, s) > maxw)
        while (n) {
            do n--; while (n && ((uint8_t)s[n] & 0xC0) == 0x80);
            while (n && s[n - 1] == ' ') n--;
            if (n > sizeof s - 4) continue;
            strcpy(s + n, "…");
            if (text_width(f, s) <= maxw) break;
        }
    text_mid(f, x, y, s, c, 255);
}
int text_wrap(font_id id, int maxw, const char *t, char (*out)[TEXT_WRAP_LEN], int max) {
    const fnt_t *f = &fonts[id]; int n = 0;
    maxw *= 16;
    while (*t && n < max) {
        while (*t == ' ' || *t == '\n' || *t == '\r' || *t == '\t') t++;
        if (!*t) break;
        const char *p = t, *cut = NULL, *last = t;
        while (*p && *p != '\n') {
            if (*p == ' ') cut = p;
            const char *q = p; utf8(&q);
            if (width16(f, t, q) > maxw || q - t >= TEXT_WRAP_LEN) break;
            last = p = q;
        }
        const char *end = !*p || *p == '\n' ? p : cut && cut > t ? cut : last > t ? last : p + 1;
        int len = end - t;
        while (len && t[len - 1] == ' ') len--;
        snprintf(out[n++], TEXT_WRAP_LEN, "%.*s", len, t);
        t = end;
    }
    return n;
}
