#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50
#define FIELD 64
#define MAX_WORDS 64

typedef struct {
    int64_t athlete, strikes;
    char handle[LIFTLOG_SLUG_MAX + 1];
} author;

static liftlog_client *c;
static char handle[FIELD], password[FIELD], token[LIFTLOG_TOKEN_MAX + 1];
static int64_t me;

static void check(int st) {
    if (st != LIFTLOG_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void relogin(void) { check(liftlog_@@ll_login(c, «handle, password», token)); }

/* Rides out a failure that only means "try again": the rate limit or an
   expired token. Returns whether the caller should repeat its call. */
static bool again(int st) {
    if (st == LIFTLOG_EXPIRED) {
        relogin();
        return true;
    }
    if (st == LIFTLOG_RATE_LIMITED) {
        int64_t ticks = 0;
        while ((st = liftlog_@@ll_retry_after(c, «token», &ticks)) == LIFTLOG_EXPIRED) relogin();
        check(st);
        if (ticks > 0) {
            while ((st = liftlog_@@ll_wait(c, «token, ticks»)) == LIFTLOG_EXPIRED) relogin();
            check(st);
        }
        return true;
    }
    return false;
}

static bool offensive(const char *text, char banned[][FIELD], int nbanned) {
    char word[LIFTLOG_TEXT_MAX + 1];
    size_t n = 0;
    for (const char *p = text;; p++) {
        if (isalpha((unsigned char)*p)) {
            word[n++] = (char)tolower((unsigned char)*p);
            continue;
        }
        word[n] = '\0';
        for (int i = 0; i < nbanned && n > 0; i++)
            if (strcmp(word, banned[i]) == 0) return true;
        n = 0;
        if (!*p) return false;
    }
}

/* Posts a club comment exactly once; count is how many the club had before. */
static void post(int64_t club, const char *text, int64_t count) {
    for (;;) {
        int64_t id = 0, now = 0;
        int st;
        while (again(st = liftlog_@@ll_comment_post(c, «token, "club", club, text», &id))) {
        }
        if (st != LIFTLOG_RETRYABLE) {
            check(st);
            return;
        }
        /* A lost answer still left the comment behind. */
        while (again(st = liftlog_@@ll_comments_count(c, «token, "club", club», &now))) {
        }
        check(st);
        if (now > count) return;
    }
}

static author *find(author *all, int64_t n, int64_t athlete) {
    for (int64_t i = 0; i < n; i++)
        if (all[i].athlete == athlete) return &all[i];
    return NULL;
}

static int by_handle(const void *x, const void *y) { return strcmp(((const author *)x)->handle, ((const author *)y)->handle); }

static void moderate(const char *name, char banned[][FIELD], int nbanned) {
    liftlog_club club;
    int st;
    while (again(st = liftlog_@@ll_club_find(c, «token, name», &club))) {
    }
    if (st == LIFTLOG_NOT_FOUND || st == LIFTLOG_INVALID) {
        printf("%s: no such club\n", name);
        return;
    }
    check(st);
    char role[LIFTLOG_SLUG_MAX + 1] = "";
    while (again(st = liftlog_@@ll_club_role(c, «token, club.id, me», role))) {
    }
    if (st != LIFTLOG_NOT_FOUND) check(st);
    if (strcmp(role, "owner") != 0 && strcmp(role, "admin") != 0) {
        printf("%s: not a moderator\n", name);
        return;
    }
    liftlog_comment *comments = NULL;
    int64_t nc = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_comment *grown = realloc(comments, (size_t)(nc + PAGE) * sizeof *comments);
        if (!grown) exit(1);
        comments = grown;
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        while (again(st = liftlog_@@ll_comments_list(c, «token, "club", club.id, cursor, PAGE», comments + nc, &got, next))) {
        }
        check(st);
        nc += got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);

    bool *bad = calloc((size_t)nc + 1, sizeof *bad);
    author *authors = calloc((size_t)nc + 1, sizeof *authors);
    if (!bad || !authors) exit(1);
    int64_t nbad = 0, na = 0;
    for (int64_t i = 0; i < nc; i++) {
        if (!offensive(comments[i].text, banned, nbanned)) continue;
        bad[i] = true;
        nbad++;
        if (!find(authors, na, comments[i].author)) authors[na++].athlete = comments[i].author;
    }
    for (int64_t i = 0; i < na; i += PAGE) {
        int64_t want[PAGE], k = 0, got = 0;
        liftlog_athlete found[PAGE];
        for (int64_t j = i; j < na && k < PAGE; j++) want[k++] = authors[j].athlete;
        while (again(st = liftlog_@@ll_athletes_get_many(c, «token, want, k», found, &got))) {
        }
        check(st);
        for (int64_t g = 0; g < got; g++) snprintf(find(authors, na, found[g].id)->handle, LIFTLOG_SLUG_MAX + 1, "%s", found[g].handle);
    }
    for (int64_t i = 0; i < nc; i++) {
        if (!bad[i]) continue;
        while (again(st = liftlog_@@ll_comment_delete(c, «token, comments[i].id»))) {
        }
        check(st);
        author *a = find(authors, na, comments[i].author);
        printf("removed %" PRId64 " by %s\n", comments[i].id, a->handle);
        if (a->athlete != me) a->strikes++;
    }
    if (na > 1) qsort(authors, (size_t)na, sizeof *authors, by_handle);
    int64_t count = nc - nbad, warned = 0, kicked = 0;
    for (int64_t i = 0; i < na; i++) {
        const author *a = &authors[i];
        if (a->strikes == 0) continue;
        if (a->strikes == 1) {
            char text[LIFTLOG_TEXT_MAX + 1];
            snprintf(text, sizeof text, "@%s please keep it civil", a->handle);
            post(club.id, text, count);
            count++;
            warned++;
            printf("warned %s\n", a->handle);
            continue;
        }
        while (again(st = liftlog_@@ll_club_kick(c, «token, club.id, a->athlete»))) {
        }
        if (st == LIFTLOG_OK) {
            kicked++;
            printf("kicked %s\n", a->handle);
        } else if (st == LIFTLOG_DENIED) {
            printf("%s: may not kick\n", a->handle);
        } else if (st == LIFTLOG_NOT_FOUND) {
            printf("%s: already gone\n", a->handle);
        } else {
            check(st);
        }
    }
    if (nbad > 0) {
        char text[LIFTLOG_TEXT_MAX + 1];
        snprintf(text, sizeof text, "Moderated: %" PRId64 " removed", nbad);
        post(club.id, text, count);
    }
    printf("%s: %" PRId64 " removed, %" PRId64 " warned, %" PRId64 " kicked\n", name, nbad, warned, kicked);
    free(comments);
    free(bad);
    free(authors);
}

int main(void) {
    static char line[8192];
    static char banned[MAX_WORDS][FIELD];
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "login %63s %63s", handle, password) != 2) return 1;
    c = liftlog_connect();
    int st = liftlog_@@ll_login(c, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        puts("login denied");
        liftlog_disconnect(c);
        return 0;
    }
    check(st);
    while (again(st = liftlog_@@ll_whoami(c, «token», &me))) {
    }
    check(st);
    while (fgets(line, sizeof line, stdin)) {
        char name[FIELD] = "";
        int used = 0, step = 0, nbanned = 0;
        if (sscanf(line, "moderate %63s%n", name, &used) != 1) continue;
        for (const char *p = line + used; nbanned < MAX_WORDS && sscanf(p, "%63s%n", banned[nbanned], &step) == 1; p += step) nbanned++;
        moderate(name, banned, nbanned);
    }
    liftlog_disconnect(c);
    return 0;
}
