#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50
#define FIELD 64
#define MAX_ARGS 64
#define MAX_HANDLES 1024

typedef struct {
    char handle[FIELD];
    int64_t id;
} known;

typedef struct {
    int64_t athlete;
    char role[LIFTLOG_SLUG_MAX + 1];
    bool wanted;
    char handle[LIFTLOG_SLUG_MAX + 1];
} member;

static liftlog_client *c;
static char token[LIFTLOG_TOKEN_MAX + 1];
static bool live;
static int64_t me;
static known ids[MAX_HANDLES];
static int nids;

static void check(int st) {
    if (st != LIFTLOG_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

/* The athlete's id, or 0 if no athlete has the handle. */
static int64_t athlete(const char *handle) {
    for (int i = 0; i < nids; i++)
        if (strcmp(ids[i].handle, handle) == 0) return ids[i].id;
    liftlog_athlete a;
    int st = liftlog_@@ll_athlete_find(c, «token, handle», &a);
    if (st != LIFTLOG_NOT_FOUND && st != LIFTLOG_INVALID) check(st);
    if (nids == MAX_HANDLES) exit(1);
    snprintf(ids[nids].handle, FIELD, "%s", handle);
    ids[nids].id = st == LIFTLOG_OK ? a.id : 0;
    return ids[nids++].id;
}

/* Prints the message for how a call ended: done on success, else the one
   for its failure status (fails, conflicts and refusals in that order). */
static void outcome(const char *club, int st, const char *done, const char *not_found, const char *denied, const char *conflict) {
    const char *msg = st == LIFTLOG_OK ? done : st == LIFTLOG_NOT_FOUND ? not_found : st == LIFTLOG_DENIED ? denied
                                                : st == LIFTLOG_CONFLICT ? conflict : NULL;
    if (!msg) check(st);
    printf("%s: %s\n", club, msg);
}

static void login(const char *handle, const char *password) {
    int st = liftlog_@@ll_login(c, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        live = false;
        printf("%s: login denied\n", handle);
        return;
    }
    check(st);
    live = true;
    check(liftlog_@@ll_whoami(c, «token», &me));
}

static void invite(const liftlog_club *club, char args[][FIELD], int nargs) {
    char role[LIFTLOG_SLUG_MAX + 1] = "";
    int st = liftlog_@@ll_club_role(c, «token, club->id, me», role);
    if (st != LIFTLOG_NOT_FOUND) check(st);
    if (strcmp(role, "owner") != 0 && strcmp(role, "admin") != 0) {
        printf("%s: not an admin\n", club->name);
        return;
    }
    for (int i = 0; i < nargs; i++) {
        int64_t a = athlete(args[i]);
        if (a == 0) {
            printf("%s: %s unknown\n", club->name, args[i]);
            continue;
        }
        char done[2 * FIELD], conflict[2 * FIELD];
        snprintf(done, sizeof done, "invited %s", args[i]);
        snprintf(conflict, sizeof conflict, "%s already in", args[i]);
        outcome(club->name, liftlog_@@ll_club_invite(c, «token, club->id, a»), done, NULL, NULL, conflict);
    }
}

static int by_handle(const void *x, const void *y) { return strcmp(((const member *)x)->handle, ((const member *)y)->handle); }

static void staff(const liftlog_club *club, char args[][FIELD], int nargs) {
    if (club->owner != me) {
        printf("%s: not the owner\n", club->name);
        return;
    }
    member *all = NULL;
    int64_t n = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_member page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        check(liftlog_@@ll_club_members(c, «token, club->id, cursor, PAGE», page, &got, next));
        member *grown = realloc(all, (size_t)(n + got + 1) * sizeof *all);
        if (!grown) exit(1);
        all = grown;
        for (int64_t i = 0; i < got; i++, n++) {
            memset(&all[n], 0, sizeof all[n]);
            all[n].athlete = page[i].athlete;
            snprintf(all[n].role, sizeof all[n].role, "%s", page[i].role);
        }
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    for (int i = 0; i < nargs; i++) {
        int64_t a = athlete(args[i]);
        member *m = NULL;
        for (int64_t j = 0; j < n && !m; j++)
            if (all[j].athlete == a) m = &all[j];
        if (a == 0) {
            printf("%s: %s unknown\n", club->name, args[i]);
        } else if (a == me) {
            printf("%s: %s is the owner\n", club->name, args[i]);
        } else if (!m) {
            printf("%s: %s not a member\n", club->name, args[i]);
        } else {
            m->wanted = true;
            if (strcmp(m->role, "member") == 0) {
                check(liftlog_@@ll_club_set_role(c, «token, club->id, a, "admin"»));
                snprintf(m->role, sizeof m->role, "admin");
                printf("%s: promoted %s\n", club->name, args[i]);
            }
        }
    }
    member *drop = malloc((size_t)(n + 1) * sizeof *drop);
    if (!drop) exit(1);
    int64_t nd = 0;
    for (int64_t j = 0; j < n; j++)
        if (strcmp(all[j].role, "admin") == 0 && !all[j].wanted) drop[nd++] = all[j];
    for (int64_t i = 0; i < nd; i += PAGE) {
        int64_t want[PAGE], k = 0, got = 0;
        liftlog_athlete found[PAGE];
        for (int64_t j = i; j < nd && k < PAGE; j++) want[k++] = drop[j].athlete;
        check(liftlog_@@ll_athletes_get_many(c, «token, want, k», found, &got));
        for (int64_t g = 0; g < got; g++)
            for (int64_t j = i; j < i + k; j++)
                if (drop[j].athlete == found[g].id) snprintf(drop[j].handle, sizeof drop[j].handle, "%s", found[g].handle);
    }
    if (nd > 1) qsort(drop, (size_t)nd, sizeof *drop, by_handle);
    for (int64_t i = 0; i < nd; i++) {
        check(liftlog_@@ll_club_set_role(c, «token, club->id, drop[i].athlete, "member"»));
        for (int64_t j = 0; j < n; j++)
            if (all[j].athlete == drop[i].athlete) snprintf(all[j].role, sizeof all[j].role, "member");
        printf("%s: demoted %s\n", club->name, drop[i].handle);
    }
    int admins = 0;
    for (int64_t j = 0; j < n; j++) admins += strcmp(all[j].role, "admin") == 0;
    printf("%s: %d admins\n", club->name, admins);
    free(all);
    free(drop);
}

static void run(const char *cmd, const char *name, char args[][FIELD], int nargs) {
    if (!live) {
        printf("%s: no session\n", name);
        return;
    }
    liftlog_club club;
    int st = liftlog_@@ll_club_find(c, «token, name», &club);
    if (st == LIFTLOG_NOT_FOUND || st == LIFTLOG_INVALID) {
        printf("%s: no such club\n", name);
        return;
    }
    check(st);
    if (strcmp(cmd, "join") == 0) {
        outcome(name, liftlog_@@ll_club_join(c, «token, club.id»), "joined", NULL, "not invited", "already a member");
        return;
    }
    if (strcmp(cmd, "leave") == 0) {
        outcome(name, liftlog_@@ll_club_leave(c, «token, club.id»), "left", "not a member", NULL, "owner cannot leave");
        return;
    }
    if (strcmp(cmd, "invite") == 0) {
        invite(&club, args, nargs);
        return;
    }
    if (strcmp(cmd, "staff") == 0) {
        staff(&club, args, nargs);
        return;
    }
    if (nargs < 1) return;
    const char *who = args[0];
    int64_t a = athlete(who);
    if (a == 0) {
        printf("%s: %s unknown\n", name, who);
        return;
    }
    char done[2 * FIELD], not_member[2 * FIELD], refused[2 * FIELD], owner[2 * FIELD];
    snprintf(not_member, sizeof not_member, "%s not a member", who);
    if (strcmp(cmd, "kick") == 0) {
        snprintf(done, sizeof done, "removed %s", who);
        snprintf(refused, sizeof refused, "may not remove %s", who);
        snprintf(owner, sizeof owner, "%s is the owner", who);
        outcome(name, liftlog_@@ll_club_kick(c, «token, club.id, a»), done, not_member, refused, owner);
    } else {
        snprintf(done, sizeof done, "handed to %s", who);
        outcome(name, liftlog_@@ll_club_transfer(c, «token, club.id, a»), done, not_member, "not the owner", "already yours");
    }
}

int main(void) {
    static char line[8192];
    static char args[MAX_ARGS][FIELD];
    c = liftlog_connect();
    while (fgets(line, sizeof line, stdin)) {
        char cmd[FIELD] = "", name[FIELD] = "";
        int nargs = 0, used = 0;
        if (sscanf(line, "%63s %63s%n", cmd, name, &used) != 2) continue;
        const char *p = line + used;
        int step = 0;
        while (nargs < MAX_ARGS && sscanf(p, "%63s%n", args[nargs], &step) == 1) {
            p += step;
            nargs++;
        }
        if (strcmp(cmd, "login") == 0)
            login(name, nargs > 0 ? args[0] : "");
        else
            run(cmd, name, args, nargs);
    }
    liftlog_disconnect(c);
    return 0;
}
