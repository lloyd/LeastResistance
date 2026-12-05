# pulse

pulse runs event streams on a virtual clock. The clock counts integer ticks
and moves only when you advance it. Sources are named streams that emit
values; derived streams compute their values from other streams; a
subscription hands each event of one stream to a callback you supply. Nothing
happens in the background: every event is emitted and delivered inside the
call that causes it, in the order fixed below.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call is a client method, counts as one call, and is saved
before it returns.

## Names, values and events

- A stream name is 1 to 16 characters from `a-z`, `0-9` and `_`. Sources and
  derived streams share one namespace.
- A subscription is named by the integer id it was given; ids count up from
  the store's next id and are never reused.
- A value is an integer from -10^12 to 10^12. A derived value outside that
  range is clamped to its nearest end.
- Ticks run from 0 to 10^12.
- An event has an `id`, the `tick` it was emitted at and its `value`. Event
  ids count up across all streams in emission order and are never reused.
- A store holds at most 100 streams and at most 100 subscriptions.

## Callbacks

A callback takes one event and returns `true` when it handled the event and
`false` when it did not. Only `true` counts as handled; any other result
counts as not handled. While a callback runs, every call on the client fails
with `conflict` (and still counts as a call), so a callback should only
record what it saw and return.

Each subscription keeps three lists of events, each in ascending id order:

- pending: events its callback handled that are not yet acknowledged,
- dead letters: events its callback did not handle,
- backlog: events that arrived while no callback was attached.

A subscription made with @@pu_subscribe has its callback attached. A
subscription loaded from the store has none until @@pu_attach gives it one;
callbacks are not saved, so every subscription is detached when the store is
next loaded.

## Delivery order

When a stream emits a value, the event takes the next event id. It goes first
to the stream's subscriptions in ascending id order: an attached one calls
its callback and puts the event on its pending list (handled) or its dead
letters (not handled); a detached one adds it to its backlog. Then the value
goes to every stream derived from this one, in ascending name order, each
finishing (depth first, with its own subscriptions and derived streams)
before the next starts.

Derived streams, by kind:

- `map`: emits `value * factor + offset`.
- `filter`: emits the value when its remainder after floored division by
  `modulus` (always from 0 to modulus - 1, also for negative values) equals
  `remainder`.
- `window`: adds values up; at every `size`-th value it emits the sum of the
  last `size` values and starts again from empty.
- `debounce`: holds the latest value and restarts a timer of `quiet` ticks
  with every value; when the timer runs out, at tick (tick of the latest
  value + quiet), it emits the held value.
- `merge`: emits every value of either of its two parents.

Advancing the clock visits, in order, only the ticks at which something is
due. At each such tick the clock is first set to it; then every debounce
stream whose timer runs out at this tick emits, in ascending name order (a
debounce stream that received a new value earlier in the same tick has
restarted its timer and does not emit); then every event scheduled for that
tick is emitted, ordered by source name and then by the order in which they
were scheduled. After the last due tick the clock is set to the target.

## Checks

Checks run in this order, and a call that fails changes nothing:

1. A call made while a callback runs fails with `conflict`.
2. A malformed stream name fails with `invalid`.
3. A missing stream or subscription fails with `not_found`.
4. The function's own checks, in the order listed with it.
5. A scripted fault fails with `retryable` (only where listed).

## Clock

### @@pu_now()

The current tick.

### @@pu_advance(«ticks»)

Advances the clock by `ticks` ticks, emitting and delivering everything due
on the way, and returns how many events were emitted on all streams. Fails
with `invalid` unless `ticks` is 0 or more and the new tick is at most 10^12.

### @@pu_advance_to(«tick»)

Advances the clock to `tick` like @@pu_advance and returns the same count.
Fails with `invalid` unless `tick` is from the current tick to 10^12.

### @@pu_next_due()

The earliest tick at which a scheduled event or a debounce timer is due.
Fails with `not_found` when nothing is due.

## Sources

### @@pu_open_source(«name»)

Creates a source. Fails with `conflict` if a stream of that name exists, then
with `conflict` if the store holds 100 streams.

### @@pu_publish(«source, value»)

Emits a value on a source now, at the current tick, delivers it, and returns
the event's id. Fails with `invalid` if the stream is not a source, then with
`invalid` for a value out of range. The store may script that a source is
jammed for a number of publishes: each of those fails with `retryable` and
emits nothing.

### @@pu_schedule(«source, tick, value»)

Schedules a value to be emitted on a source at a later tick. Fails with
`invalid` if the stream is not a source, then unless the tick is after the
current tick and at most 10^12, then for a value out of range.

### @@pu_scheduled(«source, start, limit»)

The source's scheduled events in the order they will be emitted, skipping the
first `start`, at most `limit` of them, as tick and value pairs. Fails with
`invalid` if the stream is not a source, then unless `start` is 0 or more,
then unless `limit` is 1 to 100.

### @@pu_cancel_scheduled(«source, tick»)

Removes every event scheduled on the source for that tick and returns how
many it removed. Fails with `invalid` if the stream is not a source.

## Derived streams

Each of these creates a stream `name` derived from existing streams. After
the name checks and the parents' existence, each fails with `conflict` if a
stream called `name` exists, then with its own `invalid` checks, then with
`conflict` if the store holds 100 streams. A new stream starts empty: it sees
only values its parents emit after it was created.

### @@pu_map(«name, parent, factor, offset»)

A `map` stream. Fails with `invalid` unless `factor` is from -1000 to 1000,
then unless `offset` is a valid value.

### @@pu_filter(«name, parent, modulus, remainder»)

A `filter` stream. Fails with `invalid` unless `modulus` is from 1 to 1000,
then unless `remainder` is from 0 to modulus - 1.

### @@pu_window(«name, parent, size»)

A `window` stream. Fails with `invalid` unless `size` is from 1 to 100.

### @@pu_debounce(«name, parent, quiet»)

A `debounce` stream. Fails with `invalid` unless `quiet` is from 1 to 1000.

### @@pu_merge(«name, left, right»)

A `merge` stream of two different parents. Fails with `invalid` if `left`
and `right` are the same stream.

## Streams

### @@pu_streams()

Every stream's name, ascending.

### @@pu_kind(«stream»)

The stream's kind: `source`, `map`, `filter`, `window`, `debounce` or
`merge`.

### @@pu_parents(«stream»)

The streams it is derived from: none for a source, two (left, then right)
for a merge, one otherwise.

### @@pu_children(«stream»)

The names of the streams derived directly from it, ascending.

### @@pu_emitted(«stream»)

How many events the stream has emitted, ever.

### @@pu_drop_stream(«stream»)

Deletes a stream, with its scheduled events. Fails with `conflict` if another
stream is derived from it, then with `conflict` if any subscription is on it.

## Subscriptions

### @@pu_subscribe(«stream, callback»)

Subscribes a callback to a stream, attached, and returns the new
subscription's id. It sees only events emitted after this call. Fails with
`conflict` if the store holds 100 subscriptions.

### @@pu_unsubscribe(«sub»)

Deletes a subscription. Fails with `conflict` unless its pending list, dead
letters and backlog are all empty.

### @@pu_attach(«sub, callback»)

Attaches a callback to a detached subscription, then delivers its backlog to
the callback in id order, emptying it, and returns how many of those events
the callback handled. Fails with `conflict` if a callback is attached.

### @@pu_detach(«sub»)

Detaches the subscription's callback; later events go to its backlog. Fails
with `conflict` if no callback is attached.

### @@pu_subscriptions()

Every subscription's id, ascending.

### @@pu_target(«sub»)

The name of the stream the subscription is on.

### @@pu_attached(«sub»)

Whether a callback is attached.

## Acknowledgements and dead letters

The three list readers return events with an id greater than `after`, in
ascending id order, at most `limit` of them; each fails with `invalid` unless
`limit` is 1 to 100.

### @@pu_pending(«sub, after, limit»)

Reads the pending list.

### @@pu_ack(«sub, through»)

Acknowledges every pending event with an id up to `through`, removing them,
and returns how many it removed.

### @@pu_nack(«sub, event»)

Moves one pending event to the dead letters. Fails with `not_found` if no
pending event has that id.

### @@pu_dead_letters(«sub, after, limit»)

Reads the dead letters.

### @@pu_redrive(«sub»)

Hands every dead letter, in id order, to the attached callback again: each
one handled moves to the pending list, each one not handled stays. Returns
how many moved. Fails with `conflict` if no callback is attached. The store
may script that a subscription is stalled for a number of redrives: each of
those fails with `retryable` and hands over nothing.

### @@pu_purge(«sub»)

Discards every dead letter and returns how many it discarded.

### @@pu_backlog(«sub, after, limit»)

Reads the backlog.

### @@pu_skip_backlog(«sub»)

Discards the backlog without delivering it and returns how many events it
discarded.

## Errors

`invalid`, `not_found`, `conflict`, `retryable`. Messages are for people;
programs should branch on the kind only.
