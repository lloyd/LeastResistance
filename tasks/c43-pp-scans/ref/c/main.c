#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcelpost.h"

#define WORD 128
#define MAX 4096

static const char *const ORDER[] = {"created", "labeled", "in_transit", "out_for_delivery",
                                    "delivered", "held", "lost", "cancelled"};

/* A tracking number and what looking it up gave: a parcel, "invalid" or "unknown". */
typedef struct {
    char t[WORD], p[PARCELPOST_TEXT_MAX];
} lookup;

typedef struct {
    char p[PARCELPOST_TEXT_MAX], status[PARCELPOST_TEXT_MAX];
} parcel;

static lookup found[MAX];
static parcel touched[MAX];
static int nfound, ntouched;

static void must(int st) {
    if (st != PARCELPOST_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static const char *find(parcelpost_client *c, const char *t) {
    for (int i = 0; i < nfound; i++)
        if (strcmp(found[i].t, t) == 0) return found[i].p;
    if (nfound == MAX) exit(1);
    lookup *l = &found[nfound++];
    snprintf(l->t, WORD, "%s", t);
    int st = parcelpost_@@pp_find_tracking(c, «t», l->p);
    if (st == PARCELPOST_INVALID) snprintf(l->p, PARCELPOST_TEXT_MAX, "invalid");
    else if (st == PARCELPOST_NOT_FOUND) snprintf(l->p, PARCELPOST_TEXT_MAX, "unknown");
    else must(st);
    return l->p;
}

static parcel *touch(const char *p) {
    for (int i = 0; i < ntouched; i++)
        if (strcmp(touched[i].p, p) == 0) return &touched[i];
    if (ntouched == MAX) exit(1);
    parcel *r = &touched[ntouched++];
    snprintf(r->p, PARCELPOST_TEXT_MAX, "%s", p);
    r->status[0] = '\0';
    return r;
}

int main(void) {
    static char line[4096];
    parcelpost_client *c = parcelpost_connect();
    while (fgets(line, sizeof line, stdin)) {
        char f[4][WORD] = {"", "", "", ""};
        if (sscanf(line, "%127s %127s %127s %127s", f[0], f[1], f[2], f[3]) < 1) continue;
        const char *p = find(c, f[0]);
        if (strcmp(p, "invalid") == 0 || strcmp(p, "unknown") == 0) {
            printf("%s %s\n", f[0], p);
            continue;
        }
        parcel *r = touch(p);
        char now[PARCELPOST_TEXT_MAX];
        int st;
        if (strcmp(f[1], "scan") == 0) {
            st = parcelpost_@@pp_scan(c, «p, f[2], f[3]», now);
        } else if (strcmp(f[1], "hold") == 0) {
            st = parcelpost_@@pp_hold(c, «p, f[2]»);
            snprintf(now, sizeof now, "held");
        } else {
            st = parcelpost_@@pp_release(c, «p», now);
        }
        if (st == PARCELPOST_ILLEGAL) {
            printf("%s rejected\n", f[0]);
        } else if (st == PARCELPOST_INVALID) {
            printf("%s invalid\n", f[0]);
        } else {
            must(st);
            snprintf(r->status, PARCELPOST_TEXT_MAX, "%s", now);
            printf("%s %s\n", f[0], now);
        }
    }
    for (int i = 0; i < ntouched; i++)
        if (!touched[i].status[0]) must(parcelpost_@@pp_parcel_status(c, «touched[i].p», touched[i].status));
    printf("summary %d\n", ntouched);
    for (size_t s = 0; s < sizeof ORDER / sizeof *ORDER; s++) {
        int n = 0;
        for (int i = 0; i < ntouched; i++) n += strcmp(touched[i].status, ORDER[s]) == 0;
        if (n) printf("  %s %d\n", ORDER[s], n);
    }
    parcelpost_disconnect(c);
    return 0;
}
