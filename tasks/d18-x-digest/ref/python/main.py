import sys

import docweave
import kvtape
import pulse

PAGE = 100
TRIES = 3
NEXT = "next"


def window_prefix(end):
    return f"w:{end:012d}:"


class Watch:
    """One watched subscription; its handler counts what it turns away."""

    def __init__(self, sub, floor, label):
        self.sub, self.floor, self.label = sub, floor, label
        self.rejected = 0

    def handle(self, event):
        if event.value >= self.floor:
            return True
        self.rejected += 1
        return False


class Config:
    def __init__(self, text):
        self.watches = []
        for line in text.splitlines():
            f = line.split()
            if not f:
                continue
            if f[0] == "tape":
                self.tape = f[1]
            elif f[0] == "reports":
                self.prefix = f[1]
            elif f[0] == "index":
                self.index = f[1]
            elif f[0] == "window":
                self.size, self.first, self.until = int(f[1]), int(f[2]), int(f[3])
            elif f[0] == "notify":
                self.source = f[1]
            elif f[0] == "follow":
                self.watches.append(Watch(int(f[1]), int(f[2]), line.split(" ", 3)[3]))


def weave(start, body):
    """Builds a document with a fresh builder from start(), running body on
    it, and commits; raises the failure that ends the attempt."""
    for build in range(1, TRIES + 1):
        b = start()
        try:
            body(b)
        except docweave.Broken:
            b.@@dw_abandon()
            if build == TRIES:
                raise
            continue
        except docweave.Error:
            b.@@dw_abandon()
            raise
        for attempt in range(1, TRIES + 1):
            try:
                return b.@@dw_commit()
            except docweave.Busy:
                if attempt == TRIES:
                    b.@@dw_abandon()
                    raise
    raise AssertionError("unreachable")


class Digest:
    def __init__(self, cfg):
        self.cfg = cfg
        self.events, self.docs, self.tapes = pulse.connect(), docweave.connect(), kvtape.connect()
        self.out = []
        self.clock = 0

    def say(self, text):
        self.out.append(text)

    def attach(self):
        """Attaches every watch it can; returns those that attached."""
        attached = []
        for w in self.cfg.watches:
            try:
                handled = self.events.@@pu_attach(«w.sub, w.handle»)
            except pulse.Error as e:
                self.say(f"{w.sub}: {e.kind}")
                continue
            text = f"{w.sub}: attached {handled}"
            if self.events.@@pu_dead_letters(«w.sub, 0, 1»):
                text += " " + self.redrive(w.sub)
            self.say(text)
            attached.append(w)
        return attached

    def redrive(self, sub):
        for _ in range(TRIES):
            try:
                return f"redrove {self.events.@@pu_redrive(«sub»)}"
            except pulse.Retryable:
                pass
        return "stalled"

    def due(self, sub, end):
        """The pending events up to tick end, reading no further than needed."""
        got, after = [], 0
        while True:
            page = self.events.@@pu_pending(«sub, after, PAGE»)
            got += [e for e in page if e.tick <= end]
            if len(page) < PAGE or page[-1].tick > end:
                return got
            after = page[-1].id

    def render(self, name, start, end, report):
        def body(b):
            b.@@dw_attr(«"from", str(start)»)
            b.@@dw_attr(«"to", str(end)»)
            for w, evs in report:
                if not evs:
                    continue
                b.@@dw_open_section(«w.label»)
                b.@@dw_attr(«"sub", str(w.sub)»)
                b.@@dw_open_list(«False»)
                for e in evs:
                    b.@@dw_item(«f"#{e.id} at {e.tick}: {e.value}"»)
                b.@@dw_close_list()
                total = sum(e.value for e in evs)
                b.@@dw_para(«f"total {total}"»)
                b.@@dw_close_section()

        return weave(lambda: self.docs.@@dw_begin(«name»), body)

    def record(self, end, report):
        tape, prefix = self.cfg.tape, window_prefix(end)
        live = dict(self.tapes.@@scan(«tape, prefix, "", PAGE»))
        want = [(prefix + "count", sum(len(evs) for _, evs in report))]
        want += [(f"{prefix}sub:{w.sub}", sum(e.value for e in evs)) for w, evs in report if evs]
        for key, value in want:
            if live.get(key) != value:
                self.tapes.@@put(«tape, key, value»)
        self.tapes.@@put(«tape, NEXT, end»)

    def windows(self, watches, start):
        """Handles windows from start on; returns how many and their events."""
        cfg = self.cfg
        done = total = 0
        while start + cfg.size <= cfg.until:
            end = start + cfg.size
            if self.clock < end:
                self.events.@@pu_advance_to(«end»)
                self.clock = end
            due = {w.sub: self.due(w.sub, end) for w in watches}
            report = [(w, [e for e in due[w.sub] if e.tick > start]) for w in watches]
            name = f"{cfg.prefix}{end}"
            try:
                kept = self.docs.@@dw_exists(«name»)
                made = None if kept else self.render(name, start, end, report)
            except docweave.Error as e:
                self.say(f"{end}: {e.kind}")
                break
            self.record(end, report)
            acked = 0
            for w in watches:
                if due[w.sub]:
                    acked += self.events.@@pu_ack(«w.sub, due[w.sub][-1].id»)
            count = sum(len(evs) for _, evs in report)
            how = "kept" if made is None else f"made {made}"
            self.say(f"{end}: {name} {how} events {count} acked {acked}")
            done += 1
            total += count
            start = end
        return done, total

    def listed_upto(self, name):
        """The END of the last window the existing index lists, or 0."""
        root = self.docs.@@dw_root(«name»)
        kids = self.docs.@@dw_children(«name, root»)
        if not kids:
            return root, 0
        last = kids[-1]
        try:
            return root, int(self.docs.@@dw_get_attr(«name, last, "to"»))
        except docweave.NotFound:
            return root, 0

    def recorded_after(self, upto):
        found, after = [], ""
        while True:
            page = self.tapes.@@scan(«self.cfg.tape, "w:", after, PAGE»)
            for key, value in page:
                end = int(key[2:14])
                if key.endswith(":count") and end > upto:
                    found.append((end, value))
            if len(page) < PAGE:
                return found
            after = page[-1][0]

    def index(self):
        name = self.cfg.index
        try:
            exists = self.docs.@@dw_exists(«name»)
        except docweave.Error as e:
            self.say(f"index: {e.kind}")
            return
        root, upto = self.listed_upto(name) if exists else (0, 0)
        new = self.recorded_after(upto)
        if not new:
            self.say(f"index {name} added 0")
            return

        def body(b):
            for end, n in new:
                b.@@dw_open_para()
                b.@@dw_attr(«"to", str(end)»)
                b.@@dw_plain(«f"{end}: {n} events"»)
                b.@@dw_close_para()

        def start():
            if exists:
                return self.docs.@@dw_graft(«name, root, -1»)
            return self.docs.@@dw_begin(«name»)

        try:
            weave(start, body)
        except docweave.Error as e:
            self.say(f"index: {e.kind}")
            return
        self.say(f"index {name} added {len(new)}")

    def notify(self, count):
        for _ in range(TRIES):
            try:
                eid = self.events.@@pu_publish(«self.cfg.source, count»)
            except pulse.Retryable:
                continue
            except pulse.Error as e:
                self.say(f"notify {e.kind}")
                return
            self.say(f"notified {eid}")
            return
        self.say("notify retryable")

    def run(self):
        cfg = self.cfg
        try:
            try:
                self.tapes.@@open(«cfg.tape»)
            except kvtape.NotFound:
                self.tapes.@@create(«cfg.tape»)
        except kvtape.Error as e:
            self.say(f"tape: {e.kind}")
            return
        try:
            start = self.tapes.@@get(«cfg.tape, NEXT»)
        except kvtape.NotFound:
            start = cfg.first
        self.say(f"start {start}")
        self.clock = self.events.@@pu_now()
        watches = self.attach()
        done, total = self.windows(watches, start)
        self.index()
        if total:
            self.notify(total)
        rejected = sum(w.rejected for w in watches)
        self.say(f"reported {done} windows {total} events rejected {rejected}")


def main():
    d = Digest(Config(sys.stdin.read()))
    d.run()
    sys.stdout.write("".join(line + "\n" for line in d.out))


main()
