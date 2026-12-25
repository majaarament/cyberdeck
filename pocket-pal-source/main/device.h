// The parts of the program that only exist on the knob.
#pragma once
#include "app.h"
void store_load(void);                           // settings and to-dos from flash
void store_settings(void);
void store_tick(void);
bool store_text(const char *key, char *buf, size_t n, bool write);
void wifi_start(void);
int wifi_scan(char names[][33], int max);
void wifi_retry(void);                           // new network names were saved
void web_start(void);
void net_start(void);
void net_refresh(bool weather, bool calendar, bool music);
char *spotify_begin(void);                       // free() it: the address to sign in at
const char *spotify_finish(const char *address); // NULL when it worked, else what went wrong
extern const char *FIRMWARE;
