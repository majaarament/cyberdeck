// The screens. ui_* are called by one task only, with app_lock() held.
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { P_HELLO, P_ASK, P_MUSIC, P_WEATHER, P_MEET, P_TODO, P_FOCUS, P_GAME, P_OFF, P_PHONE, PAGES };
void ui_init(void);
void ui_turn(int step);              // +1 clockwise, -1 the other way
void ui_press(void);
void ui_tap(int x, int y);
bool ui_step(void);                  // moves time on; true when the picture should be drawn again
void ui_draw(uint16_t *fb);
