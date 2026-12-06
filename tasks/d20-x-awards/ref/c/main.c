#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "docweave.h"
#include "liftlog.h"
#include "parcelpost.h"

#define PAGE 50
#define BATCH 50
#define TRIES 3
#define FIELD 64
#define LINE 512
/* A status for a medal whose quote is over the budget, apart from parcelpost's own. */
#define DEAR (-1)

static const char *const LL_KINDS[] = {"ok",      "invalid",      "not_found", "conflict", "denied",
                                       "unauthorized", "expired", "rate_limited", "retryable", "failed"};
static const char *const DW_KINDS[] = {"ok", "invalid", "not_found", "conflict", "nesting", "broken", "busy"};
static const char *const PP_KINDS[] = {"ok",      "invalid",     "not_found",    "conflict",  "denied",  "bad_address",
                                       "unavailable", "expired", "insufficient", "retryable", "illegal"};

/* A ranked contender with the record they are ranked by. */
typedef struct {
    liftlog_athlete athlete;
    liftlog_record record;
} entry;

/* The address line of one handle. */
typedef struct {
    char handle[FIELD], address[FIELD];
} destination;

static liftlog_client *site;
static docweave_client *docs;
static parcelpost_client *post;
static char coach[FIELD], password[FIELD], token[LIFTLOG_TOKEN_MAX + 1];
static char club_name[FIELD], lift[FIELD], prefix[FIELD];
static char account[FIELD], origin[FIELD], carrier[FIELD], service[FIELD];
static int64_t since, medal[4], budget, places, me, exercise;
static destination *destinations;
static int64_t n_destinations;
static int64_t shipped, postage, noted;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void *grow(void *p, size_t n) {
    void *q = realloc(p, n);
    if (!q) exit(1);
    return q;
}

static void relogin(void) { check(liftlog_@@ll_login(site, «coach, password», token)); }

/* Rides out a liftlog failure that only means "try again": the rate limit or
   an expired token. Returns whether the caller should repeat its call. */
static bool again(int st) {
    if (st == LIFTLOG_EXPIRED) {
        relogin();
        return true;
    }
    if (st == LIFTLOG_RATE_LIMITED) {
        int64_t ticks = 0;
        while ((st = liftlog_@@ll_retry_after(site, «token», &ticks)) == LIFTLOG_EXPIRED) relogin();
        check(st);
        if (ticks > 0) {
            while ((st = liftlog_@@ll_wait(site, «token, ticks»)) == LIFTLOG_EXPIRED) relogin();
            check(st);
        }
        return true;
    }
    return false;
}

/* Logs in and finds the club, the lift and the contenders. Returns false
   after printing the line for a step that failed. */
static bool setup(liftlog_athlete **contenders, int64_t *n_contenders) {
    int st = liftlog_@@ll_login(site, «coach, password», token);
    if (st != LIFTLOG_OK) {
        printf("coach: %s\n", LL_KINDS[st]);
        return false;
    }
    while (again(st = liftlog_@@ll_whoami(site, «token», &me))) {
    }
    check(st);
    liftlog_club club;
    while (again(st = liftlog_@@ll_club_find(site, «token, club_name», &club))) {
    }
    if (st != LIFTLOG_OK) {
        printf("club: %s\n", LL_KINDS[st]);
        return false;
    }
    liftlog_exercise ex;
    while (again(st = liftlog_@@ll_exercise_find(site, «token, lift», &ex))) {
    }
    if (st != LIFTLOG_OK) {
        printf("lift: %s\n", LL_KINDS[st]);
        return false;
    }
    exercise = ex.id;
    int64_t *ids = NULL, n_ids = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_member page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        while (again(st = liftlog_@@ll_club_members(site, «token, club.id, cursor, PAGE», page, &got, next))) {
        }
        check(st);
        ids = grow(ids, (size_t)(n_ids + got + 1) * sizeof *ids);
        for (int64_t i = 0; i < got; i++)
            if (page[i].athlete != me) ids[n_ids++] = page[i].athlete;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    *contenders = grow(NULL, (size_t)(n_ids + 1) * sizeof **contenders);
    *n_contenders = 0;
    for (int64_t i = 0; i < n_ids; i += BATCH) {
        int64_t n = n_ids - i < BATCH ? n_ids - i : BATCH, got = 0;
        const int64_t *chunk = ids + i;
        while (again(st = liftlog_@@ll_athletes_get_many(site, «token, chunk, n», *contenders + *n_contenders, &got))) {
        }
        check(st);
        *n_contenders += got;
    }
    free(ids);
    return true;
}

/* Finds the athlete's record of the lift from the day on. Returns a liftlog
   status; *found tells whether there is one. */
static int lift_record(int64_t athlete, liftlog_record *record, bool *found) {
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    *found = false;
    do {
        liftlog_record page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st;
        while (again(st = liftlog_@@ll_records_since(site, «token, athlete, since, cursor, PAGE», page, &got, next))) {
        }
        if (st != LIFTLOG_OK) return st;
        for (int64_t i = 0; i < got; i++) {
            if (page[i].exercise == exercise) {
                *record = page[i];
                *found = true;
            }
        }
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    return LIFTLOG_OK;
}

static int by_rank(const void *a, const void *b) {
    const entry *x = a, *y = b;
    if (x->record.grams != y->record.grams) return x->record.grams > y->record.grams ? -1 : 1;
    if (x->record.day != y->record.day) return x->record.day < y->record.day ? -1 : 1;
    return (x->athlete.id > y->athlete.id) - (x->athlete.id < y->athlete.id);
}

/* Ranks the contenders, best first, into *ranked; returns how many were hidden. */
static int64_t ranking(const liftlog_athlete *contenders, int64_t n, entry **ranked, int64_t *n_ranked) {
    int64_t hidden = 0;
    *ranked = grow(NULL, (size_t)(n + 1) * sizeof **ranked);
    *n_ranked = 0;
    for (int64_t i = 0; i < n; i++) {
        entry e = {.athlete = contenders[i]};
        bool found = false;
        int st = lift_record(contenders[i].id, &e.record, &found);
        if (st == LIFTLOG_DENIED) {
            hidden++;
            continue;
        }
        check(st);
        if (found) (*ranked)[(*n_ranked)++] = e;
    }
    qsort(*ranked, (size_t)*n_ranked, sizeof **ranked, by_rank);
    return hidden;
}

/* Adds the certificate's nodes to a builder; returns a docweave status. */
static int fill(docweave_builder *b, const char *handle, int64_t place, int64_t grams) {
    char place_text[FIELD], grams_text[FIELD], title[FIELD], text[LINE];
    snprintf(place_text, sizeof place_text, "%" PRId64, place);
    snprintf(grams_text, sizeof grams_text, "%" PRId64, grams);
    snprintf(title, sizeof title, "Place %" PRId64, place);
    snprintf(text, sizeof text, "%s lifted %" PRId64 " g", handle, grams);
    int st;
    if ((st = docweave_@@dw_attr(b, «"who", handle»))) return st;
    if ((st = docweave_@@dw_attr(b, «"place", place_text»))) return st;
    if ((st = docweave_@@dw_attr(b, «"grams", grams_text»))) return st;
    if ((st = docweave_@@dw_open_section(b, «title»))) return st;
    if ((st = docweave_@@dw_para(b, «text»))) return st;
    return docweave_@@dw_close_section(b);
}

/* Builds and commits the certificate; returns a docweave status. */
static int certificate(const char *doc, const char *handle, int64_t place, int64_t grams) {
    for (int build = 1;; build++) {
        docweave_builder *b = NULL;
        int st = docweave_@@dw_begin(docs, «doc», &b);
        if (st != DOCWEAVE_OK) return st;
        st = fill(b, handle, place, grams);
        if (st != DOCWEAVE_OK) {
            check(docweave_@@dw_abandon(b));
            if (st == DOCWEAVE_BROKEN && build < TRIES) continue;
            return st;
        }
        for (int attempt = 1;; attempt++) {
            int64_t made = 0;
            st = docweave_@@dw_commit(b, &made);
            if (st == DOCWEAVE_OK) return st;
            if (st != DOCWEAVE_BUSY || attempt == TRIES) {
                check(docweave_@@dw_abandon(b));
                return st;
            }
        }
    }
}

/* Quotes and buys the parcel's label. Returns a parcelpost status or DEAR;
   on success the label goes to label and its price to *price. */
static int buy(const char *parcel, char *label, int64_t *price) {
    char quote[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_get_quote(post, «parcel, carrier, service», quote);
    if (st != PARCELPOST_OK) return st;
    check(parcelpost_@@pp_quote_price(post, «quote», price));
    if (*price > budget) return DEAR;
    for (int failed = 0;;) {
        st = parcelpost_@@pp_buy_label(post, «quote», label);
        if (st == PARCELPOST_RETRYABLE) {
            if (++failed == TRIES) return st;
        } else if (st == PARCELPOST_EXPIRED) {
            st = parcelpost_@@pp_get_quote(post, «parcel, carrier, service», quote);
            if (st != PARCELPOST_OK) return st;
        } else {
            return st;
        }
    }
}

static void tracking(const char *label, char *out) { check(parcelpost_@@pp_label_tracking(post, «label», out)); }

static void journal(const char *doc, int64_t root, const char *key, const char *value) {
    check(docweave_@@dw_set_attr(docs, «doc, root, key, value»));
}

/* The journal's value for a key, or NULL. */
static const char *note_of(const docweave_attr *notes, int64_t n, const char *key) {
    for (int64_t i = 0; i < n; i++)
        if (strcmp(notes[i].key, key) == 0) return notes[i].value;
    return NULL;
}

static const char *address_of(const char *handle) {
    for (int64_t i = 0; i < n_destinations; i++)
        if (strcmp(destinations[i].handle, handle) == 0) return destinations[i].address;
    return NULL;
}

/* Writes the medal's part of the winner's line to out. */
static void ship(const char *doc, int64_t root, const docweave_attr *notes, int64_t n_notes, const char *handle,
                 char *out, size_t cap) {
    char id[PARCELPOST_TEXT_MAX + 1], track[PARCELPOST_TEXT_MAX], label[PARCELPOST_TEXT_MAX];
    const char *n = note_of(notes, n_notes, "label");
    if (n) {
        snprintf(id, sizeof id, "L%s", n);
        tracking(id, track);
        snprintf(out, cap, "sent %s", track);
        return;
    }
    const char *to = address_of(handle);
    if (!to) {
        snprintf(out, cap, "noaddress");
        return;
    }
    char parcel[PARCELPOST_TEXT_MAX + 1] = "";
    n = note_of(notes, n_notes, "parcel");
    if (n) {
        char status[PARCELPOST_TEXT_MAX] = "cancelled";
        snprintf(parcel, sizeof parcel, "P%s", n);
        int st = parcelpost_@@pp_parcel_status(post, «parcel», status);
        if (st != PARCELPOST_NOT_FOUND) check(st);
        if (strcmp(status, "cancelled") == 0) {
            parcel[0] = '\0';
        } else if (strcmp(status, "created") != 0) {
            /* The label was bought, but the run stopped before journaling it. */
            check(parcelpost_@@pp_parcel_label(post, «parcel», label));
            journal(doc, root, "label", label + 1);
            shipped++;
            tracking(label, track);
            snprintf(out, cap, "shipped %s", track);
            return;
        }
    }
    if (!parcel[0]) {
        int st = parcelpost_@@pp_create_parcel(post, «account, medal[0], medal[1], medal[2], medal[3]», parcel);
        if (st != PARCELPOST_OK) {
            snprintf(out, cap, "unshipped %s", PP_KINDS[st]);
            return;
        }
        journal(doc, root, "parcel", parcel + 1);
    }
    int64_t price = 0;
    int st = parcelpost_@@pp_set_route(post, «parcel, origin, to»);
    if (st == PARCELPOST_OK) st = buy(parcel, label, &price);
    if (st != PARCELPOST_OK) {
        check(parcelpost_@@pp_cancel_parcel(post, «parcel»));
        check(docweave_@@dw_del_attr(docs, «doc, root, "parcel"»));
        snprintf(out, cap, "unshipped %s", st == DEAR ? "dear" : PP_KINDS[st]);
        return;
    }
    journal(doc, root, "label", label + 1);
    shipped++;
    postage += price;
    tracking(label, track);
    snprintf(out, cap, "shipped %s", track);
}

/* Looks for a comment of yours with the text on the record. Returns a
   liftlog status; *id is its id, or 0 when there is none. */
static int posted(int64_t record, const char *text, int64_t *id) {
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    *id = 0;
    do {
        liftlog_comment page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st;
        while (again(st = liftlog_@@ll_comments_list(site, «token, "record", record, cursor, PAGE», page, &got, next))) {
        }
        if (st != LIFTLOG_OK) return st;
        for (int64_t i = 0; i < got && *id == 0; i++)
            if (page[i].author == me && strcmp(page[i].text, text) == 0) *id = page[i].id;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0] && *id == 0);
    return LIFTLOG_OK;
}

/* Posts the comment unless it is there already. Returns a liftlog status;
   the comment's id goes to *id. */
static int note_once(int64_t record, const char *text, int64_t *id) {
    int st = posted(record, text, id);
    if (st != LIFTLOG_OK || *id != 0) return st;
    for (int posts = 1;; posts++) {
        while (again(st = liftlog_@@ll_comment_post(site, «token, "record", record, text», id))) {
        }
        if (st != LIFTLOG_RETRYABLE) return st;
        /* A lost answer may hide a comment that was posted after all. */
        int found = posted(record, text, id);
        if (found != LIFTLOG_OK || *id != 0) return found;
        if (posts == TRIES) return st;
    }
}

/* Writes the comment's part of the winner's line to out. */
static void comment(const char *doc, int64_t root, const docweave_attr *notes, int64_t n_notes, int64_t record,
                    const char *text, char *out, size_t cap) {
    const char *n = note_of(notes, n_notes, "comment");
    if (n) {
        snprintf(out, cap, "comment %s", n);
        return;
    }
    int64_t id = 0;
    int st = note_once(record, text, &id);
    if (st != LIFTLOG_OK) {
        snprintf(out, cap, "uncommented %s", LL_KINDS[st]);
        return;
    }
    char value[FIELD];
    snprintf(value, sizeof value, "%" PRId64, id);
    journal(doc, root, "comment", value);
    noted++;
    snprintf(out, cap, "comment %" PRId64, id);
}

static void winner(int64_t place, const entry *e) {
    const char *handle = e->athlete.handle;
    const int64_t grams = e->record.grams;
    char doc[2 * FIELD];
    snprintf(doc, sizeof doc, "%s%" PRId64, prefix, e->athlete.id);
    printf("%s: place %" PRId64 " %" PRId64 " g doc %s", handle, place, grams, doc);
    bool exists = false;
    int st = docweave_@@dw_exists(docs, «doc», &exists);
    const char *made = "kept";
    if (st == DOCWEAVE_OK && !exists) {
        st = certificate(doc, handle, place, grams);
        made = "made";
    }
    if (st != DOCWEAVE_OK) {
        printf(" %s\n", DW_KINDS[st]);
        return;
    }
    int64_t root = 0, n_notes = 0;
    docweave_attr notes[DOCWEAVE_ATTRS_MAX];
    check(docweave_@@dw_root(docs, «doc», &root));
    check(docweave_@@dw_attrs(docs, «doc, root», notes, &n_notes));
    const char *who = note_of(notes, n_notes, "who");
    if (!who || strcmp(who, handle) != 0) {
        printf(" taken\n");
        return;
    }
    char sent[LINE], note[LINE], text[LINE];
    ship(doc, root, notes, n_notes, handle, sent, sizeof sent);
    snprintf(text, sizeof text, "Place %" PRId64 " in %s: %" PRId64 " g", place, lift, grams);
    comment(doc, root, notes, n_notes, e->record.id, text, note, sizeof note);
    printf(" %s %s %s\n", made, sent, note);
}

/* Reads the input; returns false when it is not as expected. */
static bool read_input(void) {
    char line[LINE], key[FIELD];
    while (fgets(line, sizeof line, stdin)) {
        if (sscanf(line, "%63s", key) != 1) continue;
        if (strcmp(key, "address") == 0) {
            destination d;
            if (sscanf(line, "%*s %63s %63s", d.handle, d.address) != 2) return false;
            if (address_of(d.handle)) continue;
            destinations = grow(destinations, (size_t)(n_destinations + 1) * sizeof *destinations);
            destinations[n_destinations++] = d;
        } else if (strcmp(key, "coach") == 0) {
            if (sscanf(line, "%*s %63s %63s", coach, password) != 2) return false;
        } else if (strcmp(key, "club") == 0) {
            if (sscanf(line, "%*s %63s", club_name) != 1) return false;
        } else if (strcmp(key, "lift") == 0) {
            if (sscanf(line, "%*s %63s", lift) != 1) return false;
        } else if (strcmp(key, "since") == 0) {
            if (sscanf(line, "%*s %" SCNd64, &since) != 1) return false;
        } else if (strcmp(key, "prefix") == 0) {
            if (sscanf(line, "%*s %63s", prefix) != 1) return false;
        } else if (strcmp(key, "post") == 0) {
            if (sscanf(line, "%*s %63s %63s %63s %63s", account, origin, carrier, service) != 4) return false;
        } else if (strcmp(key, "medal") == 0) {
            if (sscanf(line, "%*s %" SCNd64 " %" SCNd64 " %" SCNd64 " %" SCNd64, &medal[0], &medal[1], &medal[2],
                       &medal[3]) != 4)
                return false;
        } else if (strcmp(key, "budget") == 0) {
            if (sscanf(line, "%*s %" SCNd64, &budget) != 1) return false;
        } else if (strcmp(key, "winners") == 0) {
            if (sscanf(line, "%*s %" SCNd64, &places) != 1) return false;
        }
    }
    return true;
}

int main(void) {
    if (!read_input()) return 1;
    site = liftlog_connect();
    docs = docweave_connect();
    post = parcelpost_connect();
    if (!site || !docs || !post) return 1;
    liftlog_athlete *contenders = NULL;
    int64_t n_contenders = 0;
    if (setup(&contenders, &n_contenders)) {
        entry *ranked = NULL;
        int64_t n_ranked = 0;
        int64_t hidden = ranking(contenders, n_contenders, &ranked, &n_ranked);
        printf("ranked %" PRId64 " hidden %" PRId64 "\n", n_ranked, hidden);
        int64_t n = n_ranked < places ? n_ranked : places;
        for (int64_t i = 0; i < n; i++) winner(i + 1, &ranked[i]);
        int64_t balance = 0;
        int st = parcelpost_@@pp_balance(post, «account», &balance);
        printf("awarded %" PRId64 " shipped %" PRId64 " postage %" PRId64 " noted %" PRId64 " balance ", n, shipped,
               postage, noted);
        if (st == PARCELPOST_OK)
            printf("%" PRId64 "\n", balance);
        else
            printf("%s\n", PP_KINDS[st]);
        free(ranked);
    }
    free(contenders);
    free(destinations);
    liftlog_disconnect(site);
    docweave_disconnect(docs);
    parcelpost_disconnect(post);
    return 0;
}
