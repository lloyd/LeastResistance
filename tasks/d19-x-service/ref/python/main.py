import sys

import cronicle
import kvtape
import quant

PAGE = 100
BOOKINGS = 20
TRIES = 3
AHEAD = 100000


class Failed(Exception):
    """Ends a machine line with the kind of the failure."""

    def __init__(self, kind):
        super().__init__(kind)
        self.kind = kind


class Fleet:
    def __init__(self, tape):
        self.meters, self.calendar, self.tapes = quant.connect(), cronicle.connect(), kvtape.connect()
        self.tape = tape
        self.now = 0
        self.held = {}
        self.out = []
        self.counts = dict.fromkeys(["checked", "due", "booked", "adopted", "serviced", "retired"], 0)

    def say(self, text):
        self.out.append(text)

    def key(self, name):
        try:
            return self.tapes.@@get(«self.tape, name»)
        except kvtape.NotFound:
            return None

    def bookings(self, resource):
        """The resource's bookings from now on, read once per run, or the
        kind of the failure that stopped the read."""
        if resource not in self.held:
            got, since = [], self.now
            try:
                while True:
                    page = self.calendar.@@cr_bookings(«resource, since, self.now + AHEAD, BOOKINGS»)
                    got += page
                    if len(page) < BOOKINGS:
                        break
                    since = page[-1].start + 1
                self.held[resource] = got
            except cronicle.Error as e:
                self.held[resource] = e.kind
        return self.held[resource]

    def usage(self, series, start, unit):
        """The sum of the readings from start on, and how many were odd."""
        total, odd = quant.Quantity(0, unit), 0
        while True:
            try:
                page = self.meters.@@qu_readings(«series, start, PAGE»)
            except quant.NotFound:
                return total, odd
            for reading in page:
                try:
                    total = self.meters.@@qu_add(«total, reading»)
                    continue
                except quant.Inexact:
                    pass
                except quant.Overflow:
                    odd += 1
                    continue
                try:
                    finer = self.meters.@@qu_convert(«total, reading.unit, "exact"»)
                    total = self.meters.@@qu_add(«finer, reading»)
                except (quant.Inexact, quant.Overflow):
                    odd += 1
            if len(page) < PAGE:
                return total, odd
            start += len(page)

    def retried(self, write):
        """Runs a register write, retrying busy; returns the kind it failed
        with for good, or None."""
        for attempt in range(1, TRIES + 1):
            try:
                write()
                return None
            except quant.Busy:
                if attempt == TRIES:
                    return "busy"
            except quant.Error as e:
                return e.kind
        return None

    def serviced(self, name, series):
        try:
            length = self.meters.@@qu_series_length(«series»)
        except quant.NotFound:
            length = 0
        self.tapes.@@put(«self.tape, f"from:{name}", length»)
        self.tapes.@@remove(«self.tape, f"job:{name}"»)
        return length

    def book(self, name, resource, length):
        held = self.bookings(resource)
        if isinstance(held, str):
            return f"unbooked {held}"
        mine = [b for b in held if b.who == name]
        if mine:
            self.tapes.@@put(«self.tape, f"job:{name}", mine[0].id»)
            self.counts["adopted"] += 1
            return f"adopted {mine[0].id}"
        try:
            start = self.calendar.@@cr_first_fit(«resource, self.now, length»)
        except cronicle.NotFound:
            return "unbooked full"
        except cronicle.Error as e:
            return f"unbooked {e.kind}"
        for attempt in range(1, TRIES + 1):
            try:
                booking = self.calendar.@@cr_book(«resource, start, start + length, name»)
                break
            except cronicle.Refused:
                if attempt == TRIES:
                    return "unbooked refused"
            except cronicle.Error as e:
                return f"unbooked {e.kind}"
        held.append(cronicle.Booking(booking, resource, start, start + length, name))
        self.tapes.@@put(«self.tape, f"job:{name}", booking»)
        self.counts["booked"] += 1
        return f"booked {booking}"

    def machine(self, name, series, resource, amount, unit, length):
        try:
            interval = self.meters.@@qu_make(«amount, unit»)
        except quant.Error as e:
            raise Failed(e.kind) from e
        try:
            start = self.key(f"from:{name}") or 0
            job = self.key(f"job:{name}")
        except kvtape.Error as e:
            raise Failed(e.kind) from e
        if job is not None:
            try:
                booking = self.calendar.@@cr_booking(«job»)
            except cronicle.NotFound:
                self.tapes.@@remove(«self.tape, f"job:{name}"»)
                booking, job = None, None
            if booking is not None and booking.stop <= self.now:
                start = self.serviced(name, series)
                self.say(f"{name}: serviced {job}")
                self.counts["serviced"] += 1
                job = None
        try:
            total, odd = self.usage(series, start, interval.unit)
        except quant.Error as e:
            raise Failed(e.kind) from e
        due = self.meters.@@qu_compare(«total, interval») >= 0
        unsaved = self.retried(lambda: self.meters.@@qu_store(«f"use_{name}", total»))
        if job is not None:
            status = f"waiting {job}"
        elif not due:
            status = "ok"
        else:
            self.counts["due"] += 1
            status = self.book(name, resource, length)
        self.counts["checked"] += 1
        text = f"{status} {total.amount} {total.unit} of {interval.amount} {interval.unit}"
        if odd:
            text += f" odd {odd}"
        if unsaved:
            text += f" unsaved {unsaved}"
        return text

    def retire(self, name):
        try:
            job = self.key(f"job:{name}")
        except kvtape.Error as e:
            raise Failed(e.kind) from e
        text = "retired"
        if job is not None:
            try:
                self.calendar.@@cr_cancel(«job»)
                text += f" cancelled {job}"
            except cronicle.NotFound:
                pass
            for held in self.held.values():
                if not isinstance(held, str):
                    held[:] = [b for b in held if b.id != job]
            self.tapes.@@remove(«self.tape, f"job:{name}"»)
        try:
            self.tapes.@@remove(«self.tape, f"from:{name}"»)
        except kvtape.NotFound:
            pass

        def clear():
            try:
                self.meters.@@qu_clear(«f"use_{name}"»)
            except quant.NotFound:
                pass

        unsaved = self.retried(clear)
        if unsaved:
            text += f" unsaved {unsaved}"
        self.counts["retired"] += 1
        return text

    def run(self, today, rows):
        try:
            try:
                self.tapes.@@open(«self.tape»)
            except kvtape.NotFound:
                self.tapes.@@create(«self.tape»)
        except kvtape.Error as e:
            self.say(f"tape: {e.kind}")
            return
        try:
            date = self.calendar.@@cr_parse_date(«today»)
            self.now = self.calendar.@@cr_day_number(«date») * 1000
        except cronicle.Error as e:
            self.say(f"today: {e.kind}")
            return
        for f in rows:
            try:
                if f[0] == "machine":
                    text = self.machine(f[1], f[2], f[3], int(f[4]), f[5], int(f[6]))
                else:
                    text = self.retire(f[1])
            except Failed as e:
                text = e.kind
            self.say(f"{f[1]}: {text}")
        records = self.tapes.@@records(«self.tape»)
        if records > 2 * self.tapes.@@size(«self.tape»):
            self.say(f"compacted {self.tapes.@@compact(«self.tape»)}")
        n = self.counts
        self.say(f"checked {n['checked']} due {n['due']} booked {n['booked']} adopted {n['adopted']} "
                 f"serviced {n['serviced']} retired {n['retired']}")


def main():
    rows = [line.split() for line in sys.stdin.read().splitlines() if line.strip()]
    fleet = Fleet(rows[0][1])
    fleet.run(rows[1][1], rows[2:])
    sys.stdout.write("".join(line + "\n" for line in fleet.out))


main()
