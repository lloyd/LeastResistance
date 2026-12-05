import re
import sys
from collections import deque
from dataclasses import dataclass, field

KEY_RE = re.compile(r"[a-z]+\Z")
TS_RE = re.compile(r"[0-9]{1,15}\Z")
NUMBER_RE = re.compile(r"[0-9]{1,9}\Z")
SERVICE_RE = re.compile(r"[a-z][a-z0-9-]*\Z")
REQUEST_RE = re.compile(r"[A-Za-z0-9-]+\Z")
LEVELS = ("DEBUG", "INFO", "WARN", "ERROR")
REQUIRED = ("ts", "level", "svc", "lat")
HIST_BOUNDS = (10, 100, 1000)
TOP_ERRORS = 3


class BadLine(Exception):
    pass


@dataclass
class Record:
    line: int
    ts: int
    level: str
    service: str
    latency: int
    message: str
    request: str | None


def numbers(args, count):
    """The args as integers; raises BadLine unless there are count of them."""
    if len(args) != count or not all(NUMBER_RE.match(a) for a in args):
        raise BadLine
    return [int(a) for a in args]


def services(args, count):
    if len(args) != count or not all(SERVICE_RE.match(a) for a in args):
        raise BadLine
    return args


@dataclass
class Settings:
    slow: int = 1000
    gap: int = 10
    percentiles: tuple = (50, 90, 99)
    burst_count: int = 3
    burst_span: int = 60
    muted: set = field(default_factory=set)
    slos: dict = field(default_factory=dict)
    min_level: int = 0
    aliases: dict = field(default_factory=dict)
    quiet: int = 0

    def apply(self, name, args):
        """Applies a directive; raises BadLine unless it is a known one with valid arguments."""
        handler = getattr(self, "set_" + name, None)
        if handler is None:
            raise BadLine
        handler(args)

    def set_slow(self, args):
        (self.slow,) = numbers(args, 1)

    def set_gap(self, args):
        (self.gap,) = numbers(args, 1)

    def set_quiet(self, args):
        (self.quiet,) = numbers(args, 1)

    def set_pct(self, args):
        values = numbers(args, len(args))
        if not 1 <= len(values) <= 5 or not all(1 <= v <= 100 for v in values):
            raise BadLine
        if not all(a < b for a, b in zip(values, values[1:])):
            raise BadLine
        self.percentiles = tuple(values)

    def set_burst(self, args):
        count, span = numbers(args, 2)
        if count < 1 or span < 1:
            raise BadLine
        self.burst_count, self.burst_span = count, span

    def set_minlevel(self, args):
        if len(args) != 1 or args[0] not in LEVELS:
            raise BadLine
        self.min_level = LEVELS.index(args[0])

    def set_alias(self, args):
        source, target = services(args, 2)
        self.aliases[source] = target

    def set_mute(self, args):
        self.muted.add(services(args, 1)[0])

    def set_unmute(self, args):
        self.muted.discard(services(args, 1)[0])

    def set_slo(self, args):
        if len(args) != 3:
            raise BadLine
        services(args[:1], 1)
        target, p = numbers(args[1:], 2)
        if not 1 <= p <= 100:
            raise BadLine
        self.slos[args[0]] = (target, p)


def scan_quoted(line, i):
    """Reads the quoted value starting at line[i]; returns it and the index after it."""
    out = []
    i += 1
    while i < len(line):
        c = line[i]
        if c == '"':
            return "".join(out), i + 1
        if c == "\\":
            if i + 1 >= len(line) or line[i + 1] not in '"\\':
                raise BadLine
            out.append(line[i + 1])
            i += 2
        else:
            out.append(c)
            i += 1
    raise BadLine


def parse_pairs(line):
    """Splits a logfmt line into its key=value pairs, in order."""
    pairs = {}
    i = 0
    while i < len(line):
        eq = line.find("=", i)
        if eq < 0:
            raise BadLine
        key = line[i:eq]
        if not KEY_RE.match(key) or key in pairs:
            raise BadLine
        i = eq + 1
        if i < len(line) and line[i] == '"':
            value, i = scan_quoted(line, i)
        else:
            end = i
            while end < len(line) and line[end] not in ' "=':
                end += 1
            if end == i:
                raise BadLine
            value, i = line[i:end], end
        pairs[key] = value
        if i < len(line):
            if line[i] != " ":
                raise BadLine
            while i < len(line) and line[i] == " ":
                i += 1
    return pairs


def parse_record(line, number):
    pairs = parse_pairs(line)
    if any(k not in pairs for k in REQUIRED):
        raise BadLine
    if not TS_RE.match(pairs["ts"]) or pairs["level"] not in LEVELS:
        raise BadLine
    if not SERVICE_RE.match(pairs["svc"]) or not NUMBER_RE.match(pairs["lat"]):
        raise BadLine
    if "req" in pairs and not REQUEST_RE.match(pairs["req"]):
        raise BadLine
    return Record(number, int(pairs["ts"]), pairs["level"], pairs["svc"], int(pairs["lat"]),
                  pairs.get("msg", ""), pairs.get("req"))


def quote(text):
    return text.replace("\\", "\\\\").replace('"', '\\"')


def percentile(sorted_values, p):
    """Nearest rank: the smallest value with at least p% of values at or below it."""
    rank = -(-p * len(sorted_values) // 100)
    return sorted_values[max(rank, 1) - 1]


def mean_text(total, count):
    """total / count rounded half up to two decimals, in exact integer arithmetic."""
    hundredths = (total * 200 + count) // (2 * count)
    return f"{hundredths // 100}.{hundredths % 100:02d}"


@dataclass
class ServiceStats:
    count: int = 0
    errors: int = 0
    warnings: int = 0
    suppressed: int = 0
    total: int = 0
    first: int = 0
    last: int = 0
    latencies: list = field(default_factory=list)
    hist: list = field(default_factory=lambda: [0] * (len(HIST_BOUNDS) + 1))

    def add(self, rec):
        self.first = rec.ts if self.count == 0 else min(self.first, rec.ts)
        self.last = rec.ts if self.count == 0 else max(self.last, rec.ts)
        self.count += 1
        self.total += rec.latency
        self.latencies.append(rec.latency)
        self.hist[sum(1 for b in HIST_BOUNDS if rec.latency >= b)] += 1
        if rec.level == "ERROR":
            self.errors += 1
        elif rec.level == "WARN":
            self.warnings += 1

    def line(self, name, percentiles):
        values = sorted(self.latencies)
        pcts = " ".join(f"p{p}={percentile(values, p)}" for p in percentiles)
        hist = "/".join(str(h) for h in self.hist)
        return (f"{name} n={self.count} err={self.errors} warn={self.warnings} {pcts} max={values[-1]} "
                f"mean={mean_text(self.total, self.count)} supp={self.suppressed} hist={hist} "
                f"span={self.first}-{self.last}")


@dataclass
class Trace:
    count: int = 0
    first: int = 0
    last: int = 0
    services: set = field(default_factory=set)
    failed: bool = False

    def add(self, rec):
        self.first = rec.ts if self.count == 0 else min(self.first, rec.ts)
        self.last = rec.ts if self.count == 0 else max(self.last, rec.ts)
        self.count += 1
        self.services.add(rec.service)
        self.failed = self.failed or rec.level == "ERROR"

    def line(self, request):
        status = "failed" if self.failed else "ok"
        return (f"trace {request} n={self.count} span={self.last - self.first} "
                f"svc={','.join(sorted(self.services))} status={status}")


class BurstDetector:
    """Keeps each service's recent error timestamps, oldest first."""

    def __init__(self):
        self.recent = {}

    def error(self, rec, settings):
        times = self.recent.setdefault(rec.service, deque())
        while times and times[0] <= rec.ts - settings.burst_span:
            times.popleft()
        times.append(rec.ts)
        return len(times) == settings.burst_count


class Alerter:
    def __init__(self):
        self.last_alert = {}

    def alert(self, rec, settings, stats):
        """Returns the alert line, or None when the alert is muted or suppressed."""
        if rec.service in settings.muted:
            return None
        last = self.last_alert.get(rec.service)
        if last is not None and rec.ts < last + settings.gap:
            stats.suppressed += 1
            return None
        self.last_alert[rec.service] = rec.ts
        if rec.message:
            return f"alert {rec.ts} {rec.service}: {rec.message}"
        return f"alert {rec.ts} {rec.service}"


def classify(line, number):
    """Returns the kind of a line and, for directives and records, its content."""
    if line.strip(" \t") == "":
        return "blank", None
    if line.startswith("#"):
        return "directive", line
    try:
        return "record", parse_record(line, number)
    except BadLine:
        return "bad", None


class Aggregator:
    def __init__(self, out):
        self.out = out
        self.settings = Settings()
        self.stats = {}
        self.levels = dict.fromkeys(LEVELS, 0)
        self.error_messages = {}
        self.traces = {}
        self.bursts = BurstDetector()
        self.alerter = Alerter()
        self.records = 0
        self.bad = 0
        self.skipped = 0
        self.duplicates = 0
        self.previous = None
        self.last_ts = None
        self.pending = None
        self.seen_record = False
        self.window = None
        self.current = None
        self.late = 0

    def emit(self, text):
        self.out.append(text)

    def bad_line(self, number):
        self.bad += 1
        self.emit(f"bad {number}")

    def directive(self, line, number):
        words = line[1:].split(" ")
        try:
            if words == ["checkpoint"]:
                self.emit(f"checkpoint {number} n={self.records} bad={self.bad}")
            elif words[0] == "window":
                if self.window is not None or self.seen_record:
                    raise BadLine
                (width,) = numbers(words[1:], 1)
                if width < 1:
                    raise BadLine
                self.window = width
            else:
                self.settings.apply(words[0], words[1:])
        except BadLine:
            self.bad_line(number)

    def record(self, rec):
        rec.service = self.settings.aliases.get(rec.service, rec.service)
        if LEVELS.index(rec.level) < self.settings.min_level:
            self.skipped += 1
            return
        if self.window is not None:
            index = rec.ts // self.window
            if self.current is not None and index < self.current:
                self.late += 1
                self.emit(f"late {rec.ts} {rec.service}")
                return
            if self.current is not None and index > self.current:
                self.flush_window()
            self.current = index
        if self.settings.quiet and self.last_ts is not None and rec.ts - self.last_ts >= self.settings.quiet:
            self.emit(f"quiet {self.last_ts} {rec.ts}")
        self.last_ts = rec.ts
        self.records += 1
        stats = self.stats.setdefault(rec.service, ServiceStats())
        stats.add(rec)
        self.levels[rec.level] += 1
        if rec.request is not None:
            self.traces.setdefault(rec.request, Trace()).add(rec)
        if rec.latency >= self.settings.slow:
            self.emit(f"slow {rec.ts} {rec.service} {rec.latency}")
        if rec.level != "ERROR":
            return
        self.error_messages[rec.message] = self.error_messages.get(rec.message, 0) + 1
        if self.bursts.error(rec, self.settings):
            self.emit(f"burst {rec.ts} {rec.service}")
        alert = self.alerter.alert(rec, self.settings, stats)
        if alert is not None:
            self.emit(alert)

    def complete_pending(self):
        """A record is processed once no continuation line can follow it."""
        if self.pending is not None:
            rec, self.pending = self.pending, None
            self.record(rec)

    def feed(self, line, number):
        if line.strip(" \t") == "":
            return
        if line == self.previous:
            self.duplicates += 1
            return
        self.previous = line
        if line[0] in " \t" and self.pending is not None:
            text = line.strip(" \t")
            self.pending.message = f"{self.pending.message} | {text}" if self.pending.message else text
            return
        self.complete_pending()
        kind, item = classify(line, number)
        if kind == "record":
            self.seen_record = True
            self.pending = item
        elif kind == "directive":
            self.directive(item, number)
        elif kind == "bad":
            self.bad_line(number)

    def report_services(self):
        for name in sorted(self.stats):
            self.emit(self.stats[name].line(name, self.settings.percentiles))

    def report_slos(self):
        for name in sorted(self.settings.slos):
            if name not in self.stats:
                continue
            target, p = self.settings.slos[name]
            actual = percentile(sorted(self.stats[name].latencies), p)
            verdict = "ok" if actual <= target else "breach"
            self.emit(f"slo {name} p{p}={actual} target={target} {verdict}")

    def report_traces(self):
        for request in sorted(self.traces):
            if self.traces[request].count >= 2:
                self.emit(self.traces[request].line(request))

    def report_tail(self):
        self.emit("levels " + " ".join(f"{lv}={self.levels[lv]}" for lv in LEVELS))
        top = sorted(self.error_messages.items(), key=lambda kv: (-kv[1], kv[0]))[:TOP_ERRORS]
        for message, count in top:
            self.emit(f'top {count} "{quote(message)}"')

    def flush_window(self):
        start = self.current * self.window
        self.emit(f"window {start} {start + self.window}")
        self.report_services()
        self.report_slos()
        self.stats = {}

    def finish(self):
        self.complete_pending()
        if self.window is None:
            self.report_services()
            self.report_slos()
        elif self.current is not None:
            self.flush_window()
        self.report_tail()
        self.report_traces()
        total = f"total n={self.records} bad={self.bad} skipped={self.skipped} dup={self.duplicates}"
        self.emit(total if self.window is None else f"{total} late={self.late}")


def main():
    out = []
    agg = Aggregator(out)
    lines = sys.stdin.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    for number, line in enumerate(lines, 1):
        agg.feed(line, number)
    agg.finish()
    sys.stdout.write("".join(s + "\n" for s in out))


if __name__ == "__main__":
    main()
