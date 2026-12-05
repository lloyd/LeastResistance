#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50

typedef struct {
    int rank;
    char handle[LIFTLOG_SLUG_MAX + 1];
    liftlog_member member;
} row;

static void check(int st) {
    if (st != LIFTLOG_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static int rank(const char *role) {
    if (strcmp(role, "owner") == 0) return 0;
    if (strcmp(role, "admin") == 0) return 1;
    return 2;
}

static int by_rank_then_handle(const void *x, const void *y) {
    const row *a = x, *b = y;
    if (a->rank != b->rank) return a->rank - b->rank;
    return strcmp(a->handle, b->handle);
}

static void roster(liftlog_client *c, const char *token, const char *name) {
    liftlog_club club;
    int st = liftlog_@@ll_club_find(c, «token, name», &club);
    if (st == LIFTLOG_NOT_FOUND || st == LIFTLOG_INVALID) {
        printf("%s: no such club\n", name);
        return;
    }
    check(st);
    row *rows = NULL;
    size_t n = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_member members[PAGE];
        liftlog_athlete athletes[PAGE];
        int64_t ids[PAGE], got = 0, found = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        check(liftlog_@@ll_club_members(c, «token, club.id, cursor, PAGE», members, &got, next));
        for (int64_t i = 0; i < got; i++) ids[i] = members[i].athlete;
        if (got > 0) check(liftlog_@@ll_athletes_get_many(c, «token, ids, got», athletes, &found));
        row *grown = realloc(rows, (n + (size_t)got + 1) * sizeof *rows);
        if (!grown) exit(1);
        rows = grown;
        for (int64_t i = 0; i < got; i++) {
            row *r = &rows[n++];
            r->member = members[i];
            r->rank = rank(members[i].role);
            r->handle[0] = 0;
            for (int64_t j = 0; j < found; j++)
                if (athletes[j].id == members[i].athlete) snprintf(r->handle, sizeof r->handle, "%s", athletes[j].handle);
        }
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    qsort(rows, n, sizeof *rows, by_rank_then_handle);
    printf("%s: %zu\n", name, n);
    for (size_t i = 0; i < n; i++) printf("%s %s %" PRId64 "\n", rows[i].member.role, rows[i].handle, rows[i].member.since);
    free(rows);
}

int main(void) {
    static char line[4096];
    char handle[64] = "", password[64] = "", token[LIFTLOG_TOKEN_MAX + 1] = "";
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "login %63s %63s", handle, password) != 2) return 1;
    liftlog_client *c = liftlog_connect();
    int st = liftlog_@@ll_login(c, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        puts("login denied");
        liftlog_disconnect(c);
        return 0;
    }
    check(st);
    while (fgets(line, sizeof line, stdin)) {
        char cmd[16] = "", name[64] = "", extra[2] = "";
        if (sscanf(line, "%15s %63s %1s", cmd, name, extra) == 2 && strcmp(cmd, "club") == 0) roster(c, token, name);
    }
    liftlog_disconnect(c);
    return 0;
}
