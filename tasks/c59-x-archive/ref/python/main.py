import sys

import kvtape
import pulse

UPTO = "upto"
PAGE = 100


def event_key(eid):
    return f"e:{eid:010d}"


def retried(fn):
    while True:
        try:
            return fn()
        except pulse.Retryable:
            pass


class Archiver:
    def __init__(self, batch_size):
        self.events, self.tapes = pulse.connect(), kvtape.connect()
        self.batch_size = batch_size

    def prepare(self, sub, tape):
        """Attaches the subscription and makes sure the tape exists."""
        self.events.@@pu_attach(«sub, lambda event: True»)
        try:
            self.tapes.@@open(«tape»)
        except kvtape.NotFound:
            self.tapes.@@create(«tape»)

    def drop_tail(self, tape, watermark):
        """Removes the event puts after the watermark; returns how many."""
        tail, after = 0, event_key(watermark)
        while True:
            got = self.tapes.@@scan(«tape, "e:", after, PAGE»)
            tail += len(got)
            if len(got) < PAGE:
                break
            after = got[-1][0]
        if tail:
            end = self.tapes.@@records(«tape») - tail
            self.tapes.@@rewind(«tape, end»)
        return tail

    def pending(self, sub):
        items, after = [], 0
        while True:
            got = self.events.@@pu_pending(«sub, after, PAGE»)
            items += got
            if len(got) < PAGE:
                return items
            after = got[-1].id

    def drain(self, sub, tape):
        """The text after "SUB: " and how many events were written."""
        events, tapes = self.events, self.tapes
        try:
            self.prepare(sub, tape)
        except (pulse.Error, kvtape.Error) as e:
            return e.kind, 0
        if events.@@pu_dead_letters(«sub, 0, 1»):
            retried(lambda: events.@@pu_redrive(«sub»))
        try:
            watermark = tapes.@@get(«tape, UPTO»)
        except kvtape.NotFound:
            watermark = 0
        dropped = self.drop_tail(tape, watermark)
        pending = self.pending(sub)
        acked = 0
        if any(e.id <= watermark for e in pending):
            acked += events.@@pu_ack(«sub, watermark»)
        fresh = [e for e in pending if e.id > watermark]
        for i in range(0, len(fresh), self.batch_size):
            batch = fresh[i:i + self.batch_size]
            for e in batch:
                tapes.@@put(«tape, event_key(e.id), e.value»)
            watermark = batch[-1].id
            tapes.@@put(«tape, UPTO, watermark»)
            acked += events.@@pu_ack(«sub, watermark»)
        return f"dropped {dropped} wrote {len(fresh)} acked {acked} at {watermark}", len(fresh)


def main():
    lines = [line.split() for line in sys.stdin.read().splitlines() if line.strip()]
    a = Archiver(int(lines[0][1]))
    source = lines[1][1]
    out, total = [], 0
    for _, sub, tape in lines[2:]:
        text, wrote = a.drain(int(sub), tape)
        out.append(f"{sub}: {text}")
        total += wrote
        if wrote:
            try:
                out.append(f"notified {retried(lambda n=wrote: a.events.@@pu_publish(«source, n»))}")
            except pulse.Error as e:
                out.append(f"notify {e.kind}")
    out.append(f"archived {total}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
