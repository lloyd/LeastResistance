# pulse: redrive dead letters, then clean up

Your workspace holds pulse, an event stream library, with its reference in
`pulse.md`. Write a program that subscribes a flaky handler to a stream, lets
the clock run, retries the events the handler failed, and then cleans the
subscription up completely. Connect once and make every change through the
client: the tests check the library's final state, and a run may make at
most twice the calls a careful solution makes.

The store starts from `pulse_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

```
watch STREAM
flaky VALUE TIMES
...
run TICKS
rounds R
```

There are zero or more `flaky` lines, each naming a different VALUE. TICKS
and R are 0 or more.

## Output

Subscribe a handler to STREAM and print `watching STREAM as SUB`. If the
subscription fails, print `error KIND` with the library's error kind
(`invalid`, `not_found`, `conflict` or `retryable`) and stop.

The handler counts how many times it has been given each event (by id). It
fails an event (does not handle it) while that count is at most TIMES for a
`flaky` line whose VALUE is the event's value; it handles every other event.

Advance the clock by TICKS and print `run emitted N handled H failed F`,
with N from @@pu_advance and H and F the number of events the handler handled
and failed during that call.

Then redrive the dead letters in rounds numbered from 1, at most R of them,
stopping as soon as the subscription has no dead letters. After each round
print `round K moved M left L`, with M from @@pu_redrive and L the number of
dead letters left.

If dead letters are left after the rounds, print each as
`dead ID TICK VALUE`, in ascending id order, reading them with
@@pu_dead_letters in pages of 100, then discard them with @@pu_purge and print
`purged N`.

Acknowledge with one @@pu_ack call through the largest event id the handler
ever handled and print `acked N` with the number acknowledged; when it
handled nothing, make no call and print `acked 0`. Finally unsubscribe and
print `closed SUB`.

## Examples

These use the store in `pulse_fixture.txt`.

Input:
```
watch clicks
flaky 10 1
flaky -3 5
run 12
rounds 3
```

Output:
```
watching clicks as 7
run emitted 23 handled 2 failed 2
round 1 moved 1 left 1
round 2 moved 0 left 1
round 3 moved 0 left 1
dead 151 25 -3
purged 1
acked 3
closed 7
```

Input:
```
watch nope
flaky 1 1
run 5
rounds 2
```

Output:
```
error not_found
```

Input:
```
watch dbl
flaky 11 1
flaky 21 2
flaky -5 9
flaky 41 3
run 40
rounds 4
```

Output:
```
watching dbl as 7
run emitted 26 handled 0 failed 4
round 1 moved 1 left 3
round 2 moved 1 left 2
round 3 moved 1 left 1
round 4 moved 0 left 1
dead 153 25 -5
purged 1
acked 3
closed 7
```
