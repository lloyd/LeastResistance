# Teach a streaming log aggregator multi-line records and time windows

Your workspace already holds a working program: a streaming aggregator for logfmt log lines that prints events as it reads and a summary at the end. Change it as described under **The change**. Everything the program does now and the change does not touch must keep working exactly as it does: hidden tests check old behaviour as well as new.

## What the program does now

stdin is split into lines at `\n` and numbered from 1. Lines are handled one at a time, in order; output lines are printed in the order they arise.

1. A **blank** line (empty, or only spaces and tabs) is ignored.
2. A line equal to the previous non-blank line is a **duplicate**: it is counted and otherwise ignored.
3. A line starting with `#` is a **directive** (below).
4. Otherwise the line must be a **record**, or it is **bad**: the count of bad lines goes up and `bad <line number>` is printed.

### Records

A record line is a sequence of `key=value` pairs: the line starts with a key (no leading whitespace), and pairs are separated by one or more spaces; trailing spaces are allowed. A key is one or more lowercase letters and may appear only once. A value is either a **quoted** value, `"` up to the next unescaped `"`, where `\"` and `\\` stand for `"` and `\` and any other `\` makes the line bad, or a **bare** value of one or more characters that are not space, `"` or `=`. After a value comes the end of the line or a space. Any other shape is bad.

The keys `ts` (1 to 15 digits), `level` (`DEBUG`, `INFO`, `WARN` or `ERROR`), `svc` (a lowercase letter, then lowercase letters, digits and `-`) and `lat` (1 to 9 digits, a latency) are required. `msg` (any value; the message, empty when absent) and `req` (one or more ASCII letters, digits and `-`, a request id) are optional. Other keys are ignored. A record that breaks any of these rules is bad.

A record is processed as follows; it can print several lines, in this order:

1. If an alias is set for its service (`#alias`), the service is renamed (once, not along chains).
2. If its level is below the minimum level (`#minlevel`; order `DEBUG < INFO < WARN < ERROR`), it is **skipped**: counted, and nothing else happens.
3. If a quiet threshold `Q > 0` is set (`#quiet`) and an earlier record got this far with timestamp `P` and `ts - P ≥ Q`, print `quiet P ts`. Either way this record's `ts` becomes `P` for the next one.
4. It joins the statistics of its service, the level counts and, if it has a `req`, that request's trace.
5. If `lat ≥` the slow threshold (default 1000, `#slow`): print `slow <ts> <svc> <lat>`.
6. If the level is `ERROR`:
   - its message is counted for the top errors;
   - **burst**: the service keeps a list of its error timestamps, oldest first. Remove from the front every timestamp `≤ ts - S`, append `ts`, and if the list now holds exactly `K` timestamps print `burst <ts> <svc>` (`#burst K S`, default `K = 3`, `S = 60`);
   - **alert**: nothing if the service is muted. Otherwise, if the service has alerted before at time `A` and `ts < A + gap` (default gap 10, `#gap`), the alert is suppressed and the service's `supp` count goes up. Otherwise print `alert <ts> <svc>: <msg>` (or `alert <ts> <svc>` when the message is empty) and `A` becomes `ts`.

### Directives

A directive is `#`, a name, and arguments, all separated by single spaces. A number argument is 1 to 9 digits. Anything else starting with `#` is a bad line.

| Directive | Effect |
|---|---|
| `#slow N`, `#gap N`, `#quiet N` | set the slow threshold, the alert gap, the quiet threshold (0 turns quiet off; the default) |
| `#pct P1 ... Pk` | 1 to 5 numbers from 1 to 100, strictly increasing: the percentiles shown (default `50 90 99`) |
| `#burst K S` | two numbers, both at least 1 |
| `#minlevel L` | `L` is one of the four levels |
| `#alias A B` | records of service `A` count as service `B` from now on (both service names) |
| `#mute S`, `#unmute S` | stop or resume alerts for service `S` |
| `#slo S T P` | service `S` should have its `P`th percentile latency (1 ≤ P ≤ 100) at most `T` |
| `#checkpoint` | print `checkpoint <line number> n=<records so far> bad=<bad lines so far>` |

### The summary

At the end of input the program prints:

1. For each service with statistics, in byte order: `<svc> n=<records> err=<ERROR count> warn=<WARN count> p<P1>=<v> ... p<Pk>=<v> max=<max lat> mean=<mean> supp=<suppressed alerts> hist=<a>/<b>/<c>/<d> span=<min ts>-<max ts>`. Percentiles are by nearest rank: with the `n` latencies sorted ascending, `pP` is the one at 1-based rank `max(1, ceil(P * n / 100))`. The mean is the sum of latencies over `n`, rounded half up to two decimals and always printed with two. `hist` counts latencies below 10, from 10 to 99, from 100 to 999, and 1000 or more.
2. For each `#slo` service, in byte order, that has statistics: `slo <svc> p<P>=<v> target=<T> ok`, or `breach` in place of `ok` when `v > T`, using the latest `#slo` for that service.
3. `levels DEBUG=<a> INFO=<b> WARN=<c> ERROR=<d>`.
4. Up to three lines `top <count> "<message>"` for the most frequent ERROR messages, by count descending, then message in byte order; in the message, `\` is printed as `\\` and `"` as `\"`.
5. For each request id seen in at least two records, in byte order: `trace <req> n=<records> span=<max ts - min ts> svc=<services, sorted, comma-separated> status=<failed if any of them is an ERROR, else ok>`.
6. `total n=<records> bad=<bad lines> skipped=<skipped records> dup=<duplicates>`, where `n` counts the records that reached step 3 (as does `#checkpoint`).

Settings in force at the end of input are the ones used for the summary.

## The change

1. **Multi-line records.** A non-blank line starting with a space or a tab that comes while a record is **pending** is a continuation: the line with spaces and tabs trimmed from both ends is appended to the pending record's message, after ` | ` (or becomes the message if it is empty). A record line now becomes pending instead of being processed at once; it is processed (steps 1 to 6 above) when the next non-blank, non-duplicate line that is not a continuation arrives, before that line is handled, or at the end of input. A line starting with a space or tab when no record is pending is still bad. The duplicate rule applies to continuations too.
2. **Windows.** A new directive `#window W` (a number, at least 1) turns on tumbling windows of `W` seconds. It is allowed only once, and only before the first record line (a line that parses as a record, skipped or not); otherwise it is a bad line. Window `k` holds the timestamps from `k * W` to `(k + 1) * W - 1`. With windows on, a record that is not skipped is checked after step 2:
   - if a current window exists and the record's window is earlier, the record is **late**: count it, print `late <ts> <svc>`, and do nothing else with it (no quiet, statistics, levels, traces, slow, burst or alert);
   - if a current window exists and the record's window is later, **close** the current window first;
   - the record's window becomes the current window.

   Closing window `k` prints `window <k * W> <(k + 1) * W>`, then the service lines and `slo` lines (summary parts 1 and 2) for that window's records only, and then forgets every service's statistics (including `supp`). Alert, burst, quiet, trace, top-error, level and counter state is not reset. At the end of input, after the pending record is processed, the current window, if any, is closed in place of summary parts 1 and 2; the rest of the summary follows, and the total line ends with ` late=<late records>`. Without a `#window` directive the output is exactly as before.

## Examples

### Example 1

Input:
```
ts=100 level=INFO svc=api lat=12 req=r1
ts=105 level=ERROR svc=db lat=250 msg="connection reset" req=r1
  at pool.acquire
  at handler.run
ts=101 level=WARN svc=api lat=1500
ts=107 level=ERROR svc=db lat=3 msg="connection reset"
level=INFO ts=109 lat=7 svc=api
```

Output:
```
alert 105 db: connection reset | at pool.acquire | at handler.run
slow 101 api 1500
api n=3 err=0 warn=1 p50=12 p90=1500 p99=1500 max=1500 mean=506.33 supp=0 hist=1/1/0/1 span=100-109
db n=2 err=2 warn=0 p50=3 p90=250 p99=250 max=250 mean=126.50 supp=1 hist=1/0/1/0 span=105-107
levels DEBUG=0 INFO=2 WARN=1 ERROR=2
top 1 "connection reset"
top 1 "connection reset | at pool.acquire | at handler.run"
trace r1 n=2 span=5 svc=api,db status=failed
total n=5 bad=0 skipped=0 dup=0
```

### Example 2

Input:
```
#window 60
#pct 50 100
ts=10 level=INFO svc=web lat=5
ts=59 level=INFO svc=web lat=15
ts=61 level=ERROR svc=web lat=40 msg=boom
ts=30 level=INFO svc=web lat=1
ts=200 level=WARN svc=api lat=99
#window 10
```

Output:
```
window 0 60
web n=2 err=0 warn=0 p50=5 p100=15 max=15 mean=10.00 supp=0 hist=1/1/0/0 span=10-59
alert 61 web: boom
late 30 web
window 60 120
web n=1 err=1 warn=0 p50=40 p100=40 max=40 mean=40.00 supp=0 hist=0/1/0/0 span=61-61
bad 8
window 180 240
api n=1 err=0 warn=1 p50=99 p100=99 max=99 mean=99.00 supp=0 hist=0/1/0/0 span=200-200
levels DEBUG=0 INFO=2 WARN=1 ERROR=1
top 1 "boom"
total n=4 bad=1 skipped=0 dup=0 late=1
```

### Example 3

Input:
```
#gap 5
#burst 2 30
ts=1 level=ERROR svc=q lat=1 msg="a \"quoted\" word"
 and more
ts=3 level=ERROR svc=q lat=1 msg=x y=1
ts=3 level=ERROR svc=q lat=1 msg=x y=1
ts=9 level=ERROR svc=q lat=1 msg=x y=2
  second line
```

Output:
```
alert 1 q: a "quoted" word | and more
burst 3 q
alert 9 q: x | second line
q n=3 err=3 warn=0 p50=1 p90=1 p99=1 max=1 mean=1.00 supp=1 hist=3/0/0/0 span=1-9
levels DEBUG=0 INFO=0 WARN=0 ERROR=3
top 1 "a \"quoted\" word | and more"
top 1 "x"
top 1 "x | second line"
total n=3 bad=0 skipped=0 dup=1
```
