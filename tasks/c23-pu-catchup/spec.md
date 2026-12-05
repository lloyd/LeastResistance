# pulse: catch up detached subscriptions

Your workspace holds pulse, an event stream library, with its reference in
`pulse.md`. Write a program that attaches handlers to subscriptions stored in
the library, lets them catch up on their backlog and on the events of a
stretch of time, and reports what each handler saw. Connect once and make
every change through the client: the tests check the library's final state,
and a run may make at most twice the calls a careful solution makes.

The store starts from `pulse_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Each line but the last is `SUB FLOOR`: a subscription id and an integer. The
last line is `until TICK`.

## Output

First, for each `SUB FLOOR` line in order, attach to subscription SUB a
handler of its own: it handles an event when the event's value is at least
FLOOR and does not handle it otherwise. Print `SUB attached N`, with N the
number @@pu_attach returns. If the library reports that the subscription
does not exist, print `SUB missing`; if it reports that a callback is
already attached (the id appeared on an earlier line), print `SUB busy`. In
both cases that line attaches nothing.

Then advance the clock to TICK with @@pu_advance_to and print
`clock TICK emitted N`. If the library rejects the tick, print
`cannot advance to TICK` and leave the clock alone.

Then, for each subscription attached above, in the order of its line, print

```
SUB handled H rejected R sum S acked A
```

where H and R count the events its handler handled and did not handle
during this run (backlog and new events alike), and S is the sum of the
values it handled. Acknowledge with one @@pu_ack call through the largest
event id the handler handled, and let A be the number that call returns
(it can include events that were pending before this run); when the handler
handled nothing, make no call and print 0. Then detach the subscription.

## Examples

These use the store in `pulse_fixture.txt`.

Input:
```
3 10
6 0
until 30
```

Output:
```
3 attached 1
6 attached 1
clock 30 emitted 21
3 handled 4 rejected 2 sum 94 acked 4
6 handled 2 rejected 0 sum 36 acked 2
```

Input:
```
2 0
4 25
5 1
2 3
until 26
```

Output:
```
2 attached 0
4 attached 0
5 missing
2 busy
clock 26 emitted 14
2 handled 2 rejected 1 sum 15 acked 4
4 handled 0 rejected 1 sum 0 acked 0
```

Input:
```
3 -100
until 10
```

Output:
```
3 attached 2
cannot advance to 10
3 handled 2 rejected 0 sum 30 acked 2
```
