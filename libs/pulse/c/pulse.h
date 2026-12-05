/* pulse: event streams on a virtual clock. See pulse.md. */
#ifndef PULSE_H
#define PULSE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    PULSE_OK = 0,
    PULSE_INVALID = 1,
    PULSE_NOT_FOUND = 2,
    PULSE_CONFLICT = 3,
    PULSE_RETRYABLE = 4,
};

/* Stream names are at most 16 bytes, so a buffer of PULSE_NAME_MAX + 1 holds
   any name and any kind. */
#define PULSE_NAME_MAX 16
/* A store holds at most this many streams and this many subscriptions. */
#define PULSE_MAX_STREAMS 100
#define PULSE_MAX_SUBS 100

typedef struct pulse_client pulse_client;

/* One emitted value. */
typedef struct {
    int64_t id;
    int64_t tick;
    int64_t value;
} pulse_event;

/* One scheduled value and the tick it is due at. */
typedef struct {
    int64_t tick;
    int64_t value;
} pulse_due;

typedef char pulse_name[PULSE_NAME_MAX + 1];

/* Handles one event and returns whether it handled it. ctx is the pointer
   given with the callback; the event is valid only during the call. */
typedef bool (*pulse_callback)(const pulse_event *event, void *ctx);

/* Loads the store. Not counted as a call. Never NULL. */
pulse_client *pulse_connect(void);
void pulse_disconnect(pulse_client *c);

/* The current tick goes to *tick. */
int pulse_@@pu_now(pulse_client *c, int64_t *tick);
/* Advances the clock by ticks; how many events were emitted goes to *emitted. */
int pulse_@@pu_advance(pulse_client *c, «int64_t ticks», int64_t *emitted);
/* Advances the clock to tick; how many events were emitted goes to *emitted. */
int pulse_@@pu_advance_to(pulse_client *c, «int64_t tick», int64_t *emitted);
/* The earliest tick at which something is due goes to *tick. */
int pulse_@@pu_next_due(pulse_client *c, int64_t *tick);

/* Creates a source. */
int pulse_@@pu_open_source(pulse_client *c, «const char *name»);
/* Emits a value on a source now; the event's id goes to *event. */
int pulse_@@pu_publish(pulse_client *c, «const char *source, int64_t value», int64_t *event);
/* Schedules a value on a source at a later tick. */
int pulse_@@pu_schedule(pulse_client *c, «const char *source, int64_t tick, int64_t value»);
/* A source's scheduled values in firing order, skipping start, into out,
   which must hold limit entries; how many goes to *count. */
int pulse_@@pu_scheduled(pulse_client *c, «const char *source, int64_t start, int64_t limit», pulse_due *out,
                         int64_t *count);
/* Removes a source's values scheduled for a tick; how many goes to *removed. */
int pulse_@@pu_cancel_scheduled(pulse_client *c, «const char *source, int64_t tick», int64_t *removed);

/* Creates a stream of value * factor + offset. */
int pulse_@@pu_map(pulse_client *c, «const char *name, const char *parent, int64_t factor, int64_t offset»);
/* Creates a stream of the values with a given remainder. */
int pulse_@@pu_filter(pulse_client *c, «const char *name, const char *parent, int64_t modulus, int64_t remainder»);
/* Creates a stream of sums of size values. */
int pulse_@@pu_window(pulse_client *c, «const char *name, const char *parent, int64_t size»);
/* Creates a stream that emits a value after quiet ticks without another. */
int pulse_@@pu_debounce(pulse_client *c, «const char *name, const char *parent, int64_t quiet»);
/* Creates a stream of every value of two parents. */
int pulse_@@pu_merge(pulse_client *c, «const char *name, const char *left, const char *right»);

/* Every stream's name, ascending, into out, which must hold
   PULSE_MAX_STREAMS names; how many goes to *count. */
int pulse_@@pu_streams(pulse_client *c, pulse_name *out, int64_t *count);
/* The stream's kind goes to kind, which must hold PULSE_NAME_MAX + 1 bytes. */
int pulse_@@pu_kind(pulse_client *c, «const char *stream», char *kind);
/* The streams it is derived from into out, which must hold 2 names; how many goes to *count. */
int pulse_@@pu_parents(pulse_client *c, «const char *stream», pulse_name *out, int64_t *count);
/* The streams derived directly from it, ascending, into out, which must hold
   PULSE_MAX_STREAMS names; how many goes to *count. */
int pulse_@@pu_children(pulse_client *c, «const char *stream», pulse_name *out, int64_t *count);
/* How many events the stream has emitted goes to *count. */
int pulse_@@pu_emitted(pulse_client *c, «const char *stream», int64_t *count);
/* Deletes a stream with its scheduled values. */
int pulse_@@pu_drop_stream(pulse_client *c, «const char *stream»);

/* Subscribes a callback (called with ctx) to a stream; the id goes to *sub. */
int pulse_@@pu_subscribe(pulse_client *c, «const char *stream, pulse_callback callback, void *ctx», int64_t *sub);
/* Deletes a subscription that holds no events. */
int pulse_@@pu_unsubscribe(pulse_client *c, «int64_t sub»);
/* Attaches a callback (called with ctx) and delivers the backlog to it; how
   many it handled goes to *handled. */
int pulse_@@pu_attach(pulse_client *c, «int64_t sub, pulse_callback callback, void *ctx», int64_t *handled);
/* Detaches a subscription's callback. */
int pulse_@@pu_detach(pulse_client *c, «int64_t sub»);
/* Every subscription's id, ascending, into out, which must hold
   PULSE_MAX_SUBS ids; how many goes to *count. */
int pulse_@@pu_subscriptions(pulse_client *c, int64_t *out, int64_t *count);
/* The name of the stream it is on goes to stream, which must hold PULSE_NAME_MAX + 1 bytes. */
int pulse_@@pu_target(pulse_client *c, «int64_t sub», char *stream);
/* Whether a callback is attached goes to *attached. */
int pulse_@@pu_attached(pulse_client *c, «int64_t sub», bool *attached);

/* The list readers put events with an id after `after`, ascending, into out,
   which must hold limit events; how many goes to *count. */
int pulse_@@pu_pending(pulse_client *c, «int64_t sub, int64_t after, int64_t limit», pulse_event *out, int64_t *count);
/* Acknowledges the pending events with an id up to through; how many goes to *removed. */
int pulse_@@pu_ack(pulse_client *c, «int64_t sub, int64_t through», int64_t *removed);
/* Moves one pending event to the dead letters. */
int pulse_@@pu_nack(pulse_client *c, «int64_t sub, int64_t event»);
int pulse_@@pu_dead_letters(pulse_client *c, «int64_t sub, int64_t after, int64_t limit», pulse_event *out,
                            int64_t *count);
/* Hands the dead letters to the callback again; how many it handled goes to *moved. */
int pulse_@@pu_redrive(pulse_client *c, «int64_t sub», int64_t *moved);
/* Discards the dead letters; how many goes to *discarded. */
int pulse_@@pu_purge(pulse_client *c, «int64_t sub», int64_t *discarded);
int pulse_@@pu_backlog(pulse_client *c, «int64_t sub, int64_t after, int64_t limit», pulse_event *out, int64_t *count);
/* Discards the backlog; how many events it held goes to *discarded. */
int pulse_@@pu_skip_backlog(pulse_client *c, «int64_t sub», int64_t *discarded);

#endif
