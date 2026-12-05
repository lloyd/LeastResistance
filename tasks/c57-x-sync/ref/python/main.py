import sys

import ledger
import liftlog

TAG = "booked"
POOL = "pool"
TRIES = 3
BATCH = 20
PAGE = 50


class Session:
    """Makes liftlog calls with a token, riding out the rate limit and expired tokens."""

    def __init__(self, client, handle, password):
        self.client, self.handle, self.password = client, handle, password
        self.token = client.@@ll_login(«handle, password»)

    def __call__(self, fn):
        while True:
            try:
                return fn(self.token)
            except liftlog.RateLimited:
                self.pause()
            except liftlog.Expired:
                self.token = self.client.@@ll_login(«self.handle, self.password»)

    def pause(self):
        ticks = self(lambda token: self.client.@@ll_retry_after(«token»))
        if ticks > 0:
            self(lambda token: self.client.@@ll_wait(«token, ticks»))

    def every(self, page):
        """All items of a paged list; page(token, cursor) reads one page."""
        items, cursor = [], ""
        while True:
            got, cursor = self(lambda token, at=cursor: page(token, at))
            items += got
            if not cursor:
                return items


def post(books, draft, key, date):
    """The entry's sequence number and the posts made, or None if none committed."""
    for tries in range(1, TRIES + 1):
        try:
            return books.@@lg_post(«draft, key, date»), tries
        except ledger.Retryable:
            pass
    # A retryable failure may hide a commit, and only the key can tell.
    try:
        return books.@@lg_entry_by_key(«key»), TRIES
    except ledger.NotFound:
        return None


class Sync:
    def __init__(self, site, books, date):
        self.site, self.books, self.date = site, books, date
        self.posted = self.found = self.total = 0

    def post_load(self, s, account, workout, load):
        key = f"train:{s.handle}:{workout.key}"
        draft = self.books.@@lg_new_draft(«f"w{workout.id}"»)
        try:
            self.books.@@lg_draft_add(«draft, account, load»)
            self.books.@@lg_draft_add(«draft, POOL, -load»)
            done = post(self.books, draft, key, self.date)
        except ledger.Error as e:
            self.books.@@lg_draft_discard(«draft»)
            return e.kind
        if done is None:
            self.books.@@lg_draft_discard(«draft»)
            return "gave up"
        s(lambda token: self.site.@@ll_workout_tag(«token, workout.id, TAG»))
        self.posted += 1
        self.total += load
        return f"posted {done[0]} tries {done[1]}"

    def athlete(self, handle, password, first, last, out):
        site, books = self.site, self.books
        try:
            s = Session(site, handle, password)
        except liftlog.Denied:
            out.append(f"{handle}: login denied")
            return
        account = f"load:{handle}"
        try:
            if not books.@@lg_account_exists(«account»):
                books.@@lg_open_account(«account, "expense", "KGR"»)
                out.append(f"{handle}: opened {account}")
        except ledger.Error as e:
            out.append(f"{handle}: {e.kind}")
            return
        me = s(lambda token: site.@@ll_whoami(«token»))
        try:
            workouts = s.every(lambda token, cursor: site.@@ll_workouts_list(«token, me, first, last, cursor, PAGE»))
        except liftlog.Invalid:
            out.append(f"{handle}: invalid")
            return
        workouts = [w for w in workouts if w.key]
        if not workouts:
            return
        booked = {w.id for w in s.every(lambda token, cursor: site.@@ll_workouts_tagged(«token, me, TAG, cursor, PAGE»))}
        result, todo = {}, []
        for w in workouts:
            if w.id in booked:
                result[w.id] = "booked"
                continue
            try:
                seq = books.@@lg_entry_by_key(«f"train:{handle}:{w.key}"»)
            except ledger.Invalid:
                result[w.id] = "invalid"
                continue
            except ledger.NotFound:
                todo.append(w)
                continue
            s(lambda token, wid=w.id: site.@@ll_workout_tag(«token, wid, TAG»))
            result[w.id] = f"found {seq}"
            self.found += 1
        volume = dict.fromkeys((w.id for w in todo), 0)
        ids = [w.id for w in todo if w.sets]
        for i in range(0, len(ids), BATCH):
            chunk = ids[i:i + BATCH]
            for st in s(lambda token, chunk=chunk: site.@@ll_sets_for_workouts(«token, chunk»)):
                volume[st.workout] += st.grams * st.reps
        for w in todo:
            load = volume[w.id] // 1000
            result[w.id] = self.post_load(s, account, w, load) if load else "no load"
        out += [f"{handle} {w.key}: {result[w.id]}" for w in workouts]


def main():
    lines = [line.split() for line in sys.stdin.read().splitlines() if line.strip()]
    sync = Sync(liftlog.connect(), ledger.connect(), int(lines[0][1]))
    out = []
    for _, handle, password, first, last in lines[1:]:
        sync.athlete(handle, password, int(first), int(last), out)
    out.append(f"posted {sync.posted} found {sync.found} load {sync.total}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
