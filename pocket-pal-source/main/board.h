// The CrowPanel 2.1" knob (DHE03921D): screen, touch, knob, button, lights.
#pragma once
#include <stdbool.h>
#include <stdint.h>
void board_init(void);
uint16_t *board_canvas(void);                    // draw here, then call board_show()
void board_show(void);                           // swaps the two pictures, waits until the old one is free
void board_light(int percent);                   // backlight
void board_glow(int percent);                    // ambient light
int board_turns(void);                           // clicks since the last call, + is clockwise
bool board_button(void);                         // true once for every press
typedef enum { TOUCH_NONE, TOUCH_TAP, TOUCH_LEFT, TOUCH_RIGHT } touch_t;
touch_t board_touch(int *x, int *y);             // call often
