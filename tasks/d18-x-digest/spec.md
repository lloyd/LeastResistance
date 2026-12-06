# pulse + docweave + kvtape: windowed event reports that resume

Your workspace holds three libraries: pulse, an event stream library on a
virtual clock (`pulse.md`), docweave, a store of structured documents built
with builders (`docweave.md`), and kvtape, a store of append-only key-value
tapes (`kvtape.md`). Write a program that cuts the events reaching some
pulse subscriptions into windows of ticks, writes a report document for
each window, records each window's figures on a tape, and acknowledges the
events only once the window is recorded. An earlier run of the program may
have stopped part way, so the program must carry on from where the tape
says it got to, without writing any report twice.

Connect to each library once and go through the clients for everything: the
tests check all three libraries' final state, and a run may make at most
twice the calls a careful solution makes on each library. The stores start
from `pulse_fixture.txt`, `docweave_fixture.txt` and `kvtape_fixture.txt`
in the workspace. Hidden tests use other stores, so do not assume their
contents.

## Input

```
tape TAPE
reports PREFIX
index INDEX
window SIZE FIRST UNTIL
notify SOURCE
follow SUB FLOOR LABEL
follow SUB FLOOR LABEL
...
```

The first five lines come in this order, then one or more `follow` lines.
SIZE (1 or more), FIRST, UNTIL (both from 0 to 10^11), SUB and FLOOR are
integers; TAPE, PREFIX, INDEX and SOURCE are single words, not necessarily
valid names. LABEL is the rest of the line after the space that follows
FLOOR, and may hold single spaces.

## Setup

1. Check that TAPE exists with @@open; if it does not, create it. If either
   fails, print `tape: KIND` and stop.
2. The tape's live key `next` holds the tick the next window starts at; if
   it has none, the next window starts at FIRST. Print `start NEXT`.
3. Handle the follow lines in order. Attach a handler to SUB with
   @@pu_attach. The handler handles an event (returns true) when its value
   is FLOOR or more, and rejects it otherwise; count every event a handler
   rejects during the run, whenever that happens. If attaching fails, print
   `SUB: KIND` and leave the watch out of the rest of the run. Otherwise
   check for dead letters with one @@pu_dead_letters call of limit 1; if
   there are any, redrive them with @@pu_redrive, calling again while it
   fails with `retryable`, up to 3 calls in all. Print
   `SUB: attached H redrove M` with what the attach and the redrive
   returned, `SUB: attached H stalled` when all 3 redrives failed, or
   `SUB: attached H` when there were no dead letters.

The watches that attached are the run's watches. Handlers stay attached
until the program ends.

## Windows

The window from START to END = START + SIZE holds the events with a tick
after START and at most END. Starting at NEXT, handle one window after
another for as long as END is at most UNTIL:

1. If the clock is before END, advance it to END with @@pu_advance_to.
   Read the clock once at the start of the run with @@pu_now and keep track
   of it yourself.
2. For each watch, read the subscription's pending events with
   @@pu_pending in pages of 100, from the first, and stop after a page that
   is short or whose last event has a tick after END. The watch's due
   events are those read with a tick of at most END; its window events are
   the due events with a tick after START. (Pending events are in order of
   id, and their ticks never go down.)
3. The window's report is the document PREFIX followed by END in decimal.
   If @@dw_exists says it exists, an earlier run wrote it: leave it as it
   is. Otherwise build it with @@dw_begin:
   - the root gets the attributes `from` START and `to` END;
   - then, for each watch with window events, in watch order: a section
     titled LABEL with the attribute `sub` SUB, holding a bullet list with
     one item per window event, in order, with the text
     `#ID at TICK: VALUE`, and then a paragraph `total T`, the sum of their
     values. A watch with no window events gets no section.

   Use @@dw_attr, @@dw_open_section, @@dw_open_list, @@dw_item, @@dw_para
   and their closers; the report must hold exactly these nodes.
4. If @@dw_exists or the build fails, print `END: KIND` and stop handling
   windows. A build fails like this:
   - a builder call that fails with `broken`: abandon the builder and build
     the report again from the start with a new builder, up to 3 builds in
     all; the third `broken` fails the build;
   - a commit that fails with `busy`: commit the same builder again, up to
     3 commits in all; after the third `busy` abandon it and fail the
     build;
   - any other failure: abandon the builder and fail the build.
5. Record the window on TAPE. Its keys start with `w:`, END written with 12
   digits (zero-padded) and `:`; for END 120 that is `w:000000000120:`.
   The key ending `count` holds the number of window events of all watches
   together, and for each watch with window events the key ending `sub:SUB`
   holds the sum of their values. Read the window's live keys with one
   @@scan of its prefix (limit 100) and put only the keys that are not live
   with the right value, in the order given here. Then put `next` with
   END.
6. For each watch with due events, acknowledge them with one @@pu_ack
   through the id of the last one.
7. Print `END: NAME made N events E acked A`, with the report's name, what
   the commit returned, the number of window events of all watches and the
   sum of what @@pu_ack returned; for a report an earlier run wrote, `made N`
   is `kept`. The next window starts at END.

## Index

After the windows, bring the index document INDEX up to date, also when a
window failed. Each of its root's children is a paragraph with the
attribute `to` END holding the text `END: E events`, for the windows in
ascending order of END.

1. If @@dw_exists fails, print `index: KIND` and skip the index. If INDEX
   exists, the last window it lists is the `to` attribute of the root's
   last child (@@dw_root, @@dw_children, @@dw_get_attr); it lists none if
   the root has no children or the last child has no `to`.
2. Read the tape's live keys starting with `w:` with @@scan in pages of
   100. Every key ending `:count` stands for a window whose END is in the
   key; the windows the index must gain are those after the last one it
   lists, with E the key's value.
3. If there are none, print `index INDEX added 0`. Otherwise add one
   paragraph per window, in order, each made with @@dw_open_para,
   @@dw_attr, @@dw_plain and @@dw_close_para: with @@dw_graft appending to
   the root when INDEX exists, else with @@dw_begin for a new document.
   Handle failures as in step 4 of a window, then print
   `index INDEX added W` or, if it failed, `index: KIND`.

## End of the run

If the windows handled in this run had any window events, publish their
number on SOURCE with @@pu_publish, calling again while it fails with
`retryable`, up to 3 calls in all, and print `notified ID` with the event's
id, or `notify KIND` when it fails (after 3 calls, `notify retryable`).
Then print `reported W windows E events rejected R`: the windows printed
with `made` or `kept`, their window events, and the events the handlers
rejected.

KIND is always the failure's kind as the library's reference names it. Use
the libraries for every check: do not validate names, keys, titles or ids
yourself.

## Examples

These use the stores in `pulse_fixture.txt`, `docweave_fixture.txt` and
`kvtape_fixture.txt`.

Input:
```
tape digest
reports rep
index toc
window 20 100 200
notify audit
follow 2 0 Clicks
follow 3 10 Front door
follow 4 -100 Both
```

Output:
```
start 140
2: attached 0 redrove 0
3: attached 0 stalled
4: attached 0
160: rep160 kept events 15 acked 15
180: rep180 made 44 events 16 acked 16
200: rep200 made 30 events 9 acked 9
index toc added 3
notified 248
reported 3 windows 40 events rejected 9
```

Input:
```
tape digest
reports rep
index toc
window 20 100 240
notify audit
follow 2 0 Clicks
follow 3 10 Front door
follow 4 -100 Both
follow 6 50 Doubled
```

Output:
```
start 140
2: attached 0 redrove 0
3: attached 0 stalled
4: attached 0
6: attached 4 redrove 0
160: rep160 kept events 15 acked 19
180: rep180 made 50 events 17 acked 17
200: rep200 made 30 events 9 acked 9
220: rep220 made 64 events 24 acked 24
240: rep240 made 46 events 15 acked 15
index toc added 5
notified 308
reported 5 windows 80 events rejected 72
```

Input:
```
tape fresh
reports w
index chapters
window 30 90 200
notify audit
follow 5 0 Quiet spells
follow 6 0 Doubled
```

Output:
```
start 90
5: attached 5 redrove 0
6: attached 9 redrove 0
120: w120 made 16 events 4 acked 6
150: w150 made 22 events 7 acked 7
180: w180 made 18 events 5 acked 5
index chapters added 3
notified 232
reported 3 windows 16 events rejected 34
```
