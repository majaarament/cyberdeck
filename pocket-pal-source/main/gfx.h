// Small software renderer for a 480 x 480 RGB565 picture, plus the asset file.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define SCR 480
#define TEXT_WRAP_LEN 100
#define RGB(h) ((uint16_t)((((h) >> 19) & 31) << 11 | (((h) >> 10) & 63) << 5 | (((h) >> 3) & 31)))

typedef struct { int16_t x, y; uint16_t w, h; const uint16_t *px; const uint8_t *a; } sprite_t;
typedef struct font font_t;
typedef enum { M24, M28, B28, B34, B40, B50, B62, FONTS } font_id;

typedef bool (*asset_read_fn)(uint32_t off, void *buf, uint32_t len);
bool assets_open(asset_read_fn read);            // reads the directory and everything shared
bool assets_animal(const char *name);            // swaps the animal; keeps the old one if this fails
int assets_animal_names(char out[][16], int max);
const sprite_t *spr(const char *name);           // "eyes" is the animal's, "sun" is shared

void gfx_target(uint16_t *fb);
void gfx_fill(uint16_t c);
void gfx_copy(const uint16_t *img);
void gfx_ellipse(float cx, float cy, float rx, float ry, uint16_t c);
void gfx_round_rect(int x, int y, int w, int h, int r, uint16_t c);
void gfx_dot(float cx, float cy, float r, uint16_t c, int alpha);
void gfx_ring(float percent, uint16_t c);        // progress around the edge, from the top
void gfx_spr(const sprite_t *s, int x, int y);
int text_width(font_id f, const char *t);
void text_mid(font_id f, int x, int y, const char *t, uint16_t c, int alpha);
void text_fit(font_id f, int x, int y, int maxw, const char *t, uint16_t c);   // cut with an ellipsis
int text_wrap(font_id f, int maxw, const char *t, char (*lines)[TEXT_WRAP_LEN], int max);
bool text_drawable(const char *t);               // false when most letters are missing from the font
