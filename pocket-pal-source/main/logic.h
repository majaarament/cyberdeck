// Turning what the internet says into app_t values. No hardware here, so test/ runs it on a computer.
#pragma once
#include "app.h"

// --- calendar (iCalendar text, fed in pieces of any size) ---
typedef struct ics ics_t;
ics_t *ics_new(int64_t from, int64_t to, int32_t home_offset);      // window in UTC seconds
void ics_feed(ics_t *p, const char *data, size_t len);
int ics_finish(ics_t *p, meeting_t *out, int max, bool *valid);     // sorted by start; frees p

int64_t days_from_civil(int y, int m, int d);
void civil_from_days(int64_t days, int *y, int *m, int *d);

bool weather_parse(const char *json, app_t *a);                      // fills hours[], utc_off
bool place_parse(const char *json, float *lat, float *lon, char *name, size_t n);
const char *weather_word(int code, bool day);
const char *weather_tip(const hour_t *h, bool fahrenheit);

typedef struct { bool has, playing; char title[96], artist[96], art[200]; uint32_t pos_ms, len_ms; } track_t;
bool track_parse(const char *json, track_t *t);
bool token_parse(const char *json, char *access, size_t an, char *refresh, size_t rn, int *seconds);

char *claude_request(const app_t *a);                                // free() it
bool claude_reply(int status, const char *json, char *out, size_t n);// false: out is a friendly error
int url_encode(const char *in, char *out, size_t n);
void url_decode(char *s);
