#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kvtape.h"
#include "pulse.h"

#define UPTO "upto"
#define PAGE 100
#define FIELD 64

static const char *const PU_KINDS[] = {"ok", "invalid", "not_found", "conflict", "retryable"};
static const char *const KV_KINDS[] = {"ok", "invalid", "not_found", "conflict"};

static pulse_client *events;
static kvtape_client *tapes;
static int64_t batch_size;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static bool handle_all(const pulse_event *event, void *ctx) {
    (void)event;
    (void)ctx;
    return true;
}

static void event_key(int64_t id, char *key, size_t n) { snprintf(key, n, "e:%010" PRId64, id); }

/* Removes the event puts after the watermark; returns how many. */
static int64_t drop_tail(const char *tape, int64_t watermark) {
    static kvtape_entry entries[PAGE];
    char after[KVTAPE_KEY_MAX + 1];
    event_key(watermark, after, sizeof after);
    int64_t tail = 0, got = 0;
    do {
        check(kvtape_@@scan(tapes, «tape, "e:", after, PAGE», entries, &got));
        tail += got;
        if (got > 0) snprintf(after, sizeof after, "%s", entries[got - 1].key);
    } while (got == PAGE);
    if (tail > 0) {
        int64_t nrec = 0;
        check(kvtape_@@records(tapes, «tape», &nrec));
        int64_t end = nrec - tail;
        check(kvtape_@@rewind(tapes, «tape, end»));
    }
    return tail;
}

/* Reads every pending event of the subscription; the caller frees them. */
static pulse_event *pending_events(int64_t sub, int64_t *n) {
    pulse_event *all = NULL;
    int64_t after = 0, got = 0;
    *n = 0;
    do {
        pulse_event *grown = realloc(all, (size_t)(*n + PAGE) * sizeof *grown);
        if (!grown) exit(1);
        all = grown;
        check(pulse_@@pu_pending(events, «sub, after, PAGE», all + *n, &got));
        *n += got;
        if (got > 0) after = all[*n - 1].id;
    } while (got == PAGE);
    return all;
}

/* Drains one subscription; prints its line and returns how many events it wrote. */
static int64_t drain(const char *name, int64_t sub, const char *tape) {
    int64_t handled = 0, n = 0;
    int st = pulse_@@pu_attach(events, «sub, handle_all, NULL», &handled);
    if (st != PULSE_OK) {
        printf("%s: %s\n", name, PU_KINDS[st]);
        return 0;
    }
    st = kvtape_@@open(tapes, «tape»);
    if (st == KVTAPE_NOT_FOUND) st = kvtape_@@create(tapes, «tape»);
    if (st != KVTAPE_OK) {
        printf("%s: %s\n", name, KV_KINDS[st]);
        return 0;
    }
    pulse_event dead[1];
    check(pulse_@@pu_dead_letters(events, «sub, 0, 1», dead, &n));
    if (n > 0) {
        int64_t moved = 0;
        while ((st = pulse_@@pu_redrive(events, «sub», &moved)) == PULSE_RETRYABLE) {
        }
        check(st);
    }
    int64_t watermark = 0;
    st = kvtape_@@get(tapes, «tape, UPTO», &watermark);
    if (st == KVTAPE_NOT_FOUND)
        watermark = 0;
    else
        check(st);
    int64_t dropped = drop_tail(tape, watermark), acked = 0, removed = 0, wrote = 0;
    pulse_event *pending = pending_events(sub, &n);
    bool old = false;
    for (int64_t i = 0; i < n; i++) old = old || pending[i].id <= watermark;
    if (old) {
        check(pulse_@@pu_ack(events, «sub, watermark», &removed));
        acked += removed;
    }
    int64_t in_batch = 0, offset = 0;
    for (int64_t i = 0; i < n; i++) {
        if (pending[i].id <= watermark) continue;
        char key[KVTAPE_KEY_MAX + 1];
        event_key(pending[i].id, key, sizeof key);
        check(kvtape_@@put(tapes, «tape, key, pending[i].value», &offset));
        wrote++;
        in_batch++;
        if (in_batch == batch_size || i + 1 == n) {
            int64_t through = pending[i].id;
            check(kvtape_@@put(tapes, «tape, UPTO, through», &offset));
            check(pulse_@@pu_ack(events, «sub, through», &removed));
            acked += removed;
            watermark = through;
            in_batch = 0;
        }
    }
    free(pending);
    printf("%s: dropped %" PRId64 " wrote %" PRId64 " acked %" PRId64 " at %" PRId64 "\n", name, dropped, wrote, acked,
           watermark);
    return wrote;
}

int main(void) {
    events = pulse_connect();
    tapes = kvtape_connect();
    static char line[512];
    char source[FIELD] = "";
    int64_t total = 0;
    while (fgets(line, sizeof line, stdin)) {
        char word[FIELD], name[FIELD], tape[FIELD];
        long long a = 0;
        if (sscanf(line, "%63s", word) != 1) continue;
        if (strcmp(word, "batch") == 0) {
            if (sscanf(line, "%*s %lld", &a) == 1) batch_size = a;
        } else if (strcmp(word, "notify") == 0) {
            sscanf(line, "%*s %63s", source);
        } else if (sscanf(line, "%*s %63s %63s", name, tape) == 2) {
            int64_t wrote = drain(name, strtoll(name, NULL, 10), tape);
            total += wrote;
            if (wrote == 0) continue;
            int64_t id = 0;
            int st;
            while ((st = pulse_@@pu_publish(events, «source, wrote», &id)) == PULSE_RETRYABLE) {
            }
            if (st == PULSE_OK)
                printf("notified %" PRId64 "\n", id);
            else
                printf("notify %s\n", PU_KINDS[st]);
        }
    }
    printf("archived %" PRId64 "\n", total);
    pulse_disconnect(events);
    kvtape_disconnect(tapes);
    return 0;
}
