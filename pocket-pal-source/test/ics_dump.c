// ics_dump <file> <from> <to> <home offset> <piece size>: prints what the knob would show
#include <stdio.h>
#include <stdlib.h>
#include "logic.h"
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); ics_t *p = ics_new(atoll(v[2]), atoll(v[3]), atoi(v[4])); char b[4096]; size_t n, k = atoi(v[5]);
    static meeting_t m[48]; bool ok;
    while ((n = fread(b, 1, k, f))) ics_feed(p, b, n);
    n = ics_finish(p, m, 48, &ok);
    if (!ok) puts("not a calendar");
    for (size_t i = 0; i < n; i++) printf("%lld %lld %s\n", (long long)m[i].start, (long long)m[i].end, m[i].title);
    return c - c;
}
