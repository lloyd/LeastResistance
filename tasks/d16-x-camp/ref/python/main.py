import sys

import cronicle
import ledger
import liftlog

PAGE = 50
BATCH = 50
BOOKINGS = 20
TRIES = 3
INCOME = "income:camp"


class Session:
    """Makes liftlog calls with a token, riding out the rate limit and expired tokens."""

    def __init__(self, site, handle, password):
        self.site, self.handle, self.password = site, handle, password
        self.token = site.@@ll_login(«handle, password»)

    def __call__(self, fn):
        while True:
            try:
                return fn(self.token)
            except liftlog.RateLimited:
                self.pause()
            except liftlog.Expired:
                self.token = self.site.@@ll_login(«self.handle, self.password»)

    def pause(self):
        ticks = self(lambda token: self.site.@@ll_retry_after(«token»))
        if ticks > 0:
            self(lambda token: self.site.@@ll_wait(«token, ticks»))

    def every(self, page):
        """All items of a paged list; page(token, cursor) reads one page."""
        items, cursor = [], ""
        while True:
            got, cursor = self(lambda token, at=cursor: page(token, at))
            items += got
            if not cursor:
                return items


class Track:
    def __init__(self, level, resource, sessions, fee):
        self.level, self.resource = level, resource
        self.sessions, self.fee = int(sessions), int(fee)
        self.held = None
        self.failure = None


class Camp:
    def __init__(self, cfg):
        self.site, self.cal, self.books = liftlog.connect(), cronicle.connect(), ledger.connect()
        self.cfg = cfg
        self.camp, self.date, self.currency = cfg["camp"][0], int(cfg["camp"][1]), cfg["camp"][2]
        self.days, self.length = int(cfg["days"][0]), int(cfg["length"][0])
        self.threshold = int(cfg["cutoff"][1])
        self.tracks = {level: Track(level, *cfg[level]) for level in ("heavy", "light")}
        self.billed = self.booked = self.total = 0

    def setup(self):
        """Logs in and resolves the club, the lift and the first day; the line
        to print when one of them fails, else None."""
        handle, password = self.cfg["coach"]
        try:
            self.s = Session(self.site, handle, password)
        except liftlog.Error as e:
            return f"coach: {e.kind}"
        s, site = self.s, self.site
        me = s(lambda token: site.@@ll_whoami(«token»))
        name = self.cfg["club"][0]
        try:
            club = s(lambda token: site.@@ll_club_find(«token, name»))
        except liftlog.Error as e:
            return f"club: {e.kind}"
        lift = self.cfg["cutoff"][0]
        try:
            self.exercise = s(lambda token: site.@@ll_exercise_find(«token, lift»)).id
        except liftlog.Error as e:
            return f"lift: {e.kind}"
        try:
            first = self.cal.@@cr_parse_date(«self.cfg["start"][0]»)
            self.first = self.cal.@@cr_day_number(«first»)
        except cronicle.Error as e:
            return f"start: {e.kind}"
        members = s.every(lambda token, cursor: site.@@ll_club_members(«token, club.id, cursor, PAGE»))
        ids = [m.athlete for m in members if m.athlete != me]
        self.attendees = []
        for i in range(0, len(ids), BATCH):
            chunk = ids[i:i + BATCH]
            self.attendees += s(lambda token, chunk=chunk: site.@@ll_athletes_get_many(«token, chunk»))
        return None

    def held(self, track):
        """Every camp booking on the track's resource, read once per run."""
        if track.held is None and track.failure is None:
            since, till = self.first * 1000, (self.first + self.days) * 1000
            track.held = []
            try:
                while True:
                    page = self.cal.@@cr_bookings(«track.resource, since, till, BOOKINGS»)
                    track.held += page
                    if len(page) < BOOKINGS:
                        break
                    since = page[-1].start + 1
            except cronicle.Error as e:
                track.held, track.failure = None, e.kind
        return track.held

    def book_one(self, track, handle, since):
        """Books the next session at or after since; its id and start, or raises."""
        start = self.cal.@@cr_first_fit(«track.resource, since, self.length»)
        if start // 1000 >= self.first + self.days:
            raise LookupError("full")
        stop = start + self.length
        refused = 0
        while True:
            try:
                return self.cal.@@cr_book(«track.resource, start, stop, handle»), start
            except cronicle.Refused:
                refused += 1
                if refused == TRIES:
                    raise

    def book(self, track, handle, mine):
        """Books sessions until the athlete holds the track's count; the kind
        of the failure that stopped it, or None."""
        since = self.first * 1000
        if mine:
            since = (mine[-1][1] // 1000 + 1) * 1000
        while len(mine) < track.sessions:
            try:
                got = self.book_one(track, handle, since)
            except LookupError:
                return "full"
            except cronicle.NotFound:
                return "full"
            except cronicle.Error as e:
                return e.kind
            mine.append(got)
            since = (got[1] // 1000 + 1) * 1000
        return None

    def release(self, mine):
        for booking, _ in mine:
            self.cal.@@cr_cancel(«booking»)

    def bill(self, account, key, amount):
        """The entry's sequence number, or the kind of the failure."""
        books = self.books
        draft = books.@@lg_new_draft(«"camp"»)
        try:
            books.@@lg_draft_add(«draft, account, amount»)
            books.@@lg_draft_add(«draft, INCOME, -amount»)
            for _ in range(TRIES):
                try:
                    return books.@@lg_post(«draft, key, self.date»)
                except ledger.Retryable:
                    pass
            # A retryable failure may hide a commit, and only the key can tell.
            try:
                return books.@@lg_entry_by_key(«key»)
            except ledger.NotFound:
                why = "retryable"
        except ledger.Error as e:
            why = e.kind
        books.@@lg_draft_discard(«draft»)
        return why

    def athlete(self, a):
        books, site = self.books, self.site
        key = f"camp:{self.camp}:{a.handle}"
        try:
            return f"billed {books.@@lg_entry_by_key(«key»)}"
        except ledger.NotFound:
            pass
        except ledger.Error as e:
            return e.kind
        try:
            record = self.s(lambda token: site.@@ll_record_find(«token, a.id, self.exercise»))
            level = "heavy" if record.grams >= self.threshold else "light"
        except liftlog.Denied:
            return "hidden"
        except liftlog.NotFound:
            level = "light"
        track = self.tracks[level]
        account = f"receivable:{a.handle}"
        try:
            if not books.@@lg_account_exists(«account»):
                books.@@lg_open_account(«account, "asset", self.currency»)
        except ledger.Error as e:
            return e.kind
        held = self.held(track)
        if held is None:
            return f"unbooked {track.failure}"
        mine = [(b.id, b.start) for b in held if b.who == a.handle]
        before = len(mine)
        why = self.book(track, a.handle, mine)
        if why is not None:
            self.release(mine)
            return f"unbooked {why}"
        amount = track.sessions * track.fee
        seq = self.bill(account, key, amount)
        if isinstance(seq, str):
            self.release(mine)
            return f"unbilled {seq}"
        self.billed += 1
        self.booked += len(mine) - before
        self.total += amount
        return f"{level} billed {seq} sessions " + " ".join(str(booking) for booking, _ in mine)


def main():
    cfg = {}
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if f:
            cfg[f[0]] = f[1:]
    camp = Camp(cfg)
    failed = camp.setup()
    if failed:
        print(failed)
        return
    out = [f"{a.handle}: {camp.athlete(a)}" for a in camp.attendees]
    out.append(f"camp {camp.camp} billed {camp.billed} sessions {camp.booked} total {camp.total}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
