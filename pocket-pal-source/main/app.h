// Shared state. Everything in app_t is guarded by app_lock().
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_TASKS 6
#define MAX_HIST 20
#define MAX_MEETS 6
#define MAX_HOURS 4
#define TEXT_LEN 64
#define COVER_PX 480

typedef struct { int64_t start, end; char title[TEXT_LEN], room[48], notes[400]; } meeting_t;
typedef struct { int64_t at; int temp, code; bool day; } hour_t;
typedef enum { SRC_OFF, SRC_WAIT, SRC_OK, SRC_ERROR } src_t;       // not set up, first try, fine, last try failed
typedef enum { WIFI_SETUP, WIFI_JOINING, WIFI_ONLINE } wifi_t;
typedef enum { CMD_PLAY, CMD_PAUSE, CMD_NEXT, CMD_PREV } music_cmd_t;

typedef struct {                                                   // kept in flash
    char ssid[2][33], pass[2][65];
    char animal[16], city[48];
    float lat, lon;
    bool has_place, fahrenheit, h12;
    char calendar[512];
    char claude_key[160], claude_model[32];
    char spotify_id[64], spotify_refresh[640];
    uint8_t brightness;                                            // 10..100
} settings_t;

typedef struct {
    settings_t set;
    // clock: UTC seconds (0 until the internet told us) and the home offset
    int64_t now; int32_t utc_off; uint32_t ms;
    wifi_t wifi; char ap_name[24], ap_pass[12], ip[16], pin[8];
    src_t wx_state, cal_state, music_state;
    hour_t hours[MAX_HOURS]; int nhours;
    meeting_t meets[MAX_MEETS]; int nmeets;
    char tasks[MAX_TASKS][TEXT_LEN]; int ntasks;
    char hist[MAX_HIST][TEXT_LEN]; int nhist, done; int32_t done_day;
    struct { bool has, playing; char title[96], artist[96], art_url[200]; uint32_t pos_ms, len_ms, at_ms; } song;
    uint16_t *cover;                                               // COVER_PX square, or NULL
    // the running question
    char question[200], answer[1200]; bool brief, waiting, answered, answer_err; int ask_id;
    char chat[3][2][400]; int nchat;
    // wishes from the phone page
    bool show_todo, show_ask, animal_changed;
    bool changed;                                                  // something on the screen may be out of date
    bool music_on_screen;
    // what the screen wants from the board
    int backlight; bool glow;                                      // 0..100, soft light around the knob
} app_t;

extern app_t A;
void app_lock(void);
void app_unlock(void);

// Called by the screens, done by the device in the background (or faked in the tests).
void plat_ask(void);                     // A.question is set
void plat_music(music_cmd_t c);
void plat_save_tasks(void);
