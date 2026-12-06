import sys

import docweave
import liftlog
import parcelpost

PAGE = 50
BATCH = 50
TRIES = 3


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


class TooDear(Exception):
    """The quote costs more than the budget allows."""


class Awards:
    def __init__(self, cfg, addresses):
        self.site, self.docs, self.post = liftlog.connect(), docweave.connect(), parcelpost.connect()
        self.cfg, self.addresses = cfg, addresses
        self.lift, self.since, self.prefix = cfg["lift"][0], int(cfg["since"][0]), cfg["prefix"][0]
        self.account, self.origin, self.carrier, self.service = cfg["post"]
        self.medal = [int(x) for x in cfg["medal"]]
        self.budget, self.winners = int(cfg["budget"][0]), int(cfg["winners"][0])
        self.shipped = self.postage = self.noted = 0

    def setup(self):
        """Logs in and finds the club, the lift and the contenders; the line to
        print when one of them fails, else None."""
        handle, password = self.cfg["coach"]
        try:
            self.s = Session(self.site, handle, password)
        except liftlog.Error as e:
            return f"coach: {e.kind}"
        s, site = self.s, self.site
        self.me = s(lambda token: site.@@ll_whoami(«token»))
        name = self.cfg["club"][0]
        try:
            club = s(lambda token: site.@@ll_club_find(«token, name»))
        except liftlog.Error as e:
            return f"club: {e.kind}"
        try:
            self.exercise = s(lambda token: site.@@ll_exercise_find(«token, self.lift»)).id
        except liftlog.Error as e:
            return f"lift: {e.kind}"
        members = s.every(lambda token, cursor: site.@@ll_club_members(«token, club.id, cursor, PAGE»))
        ids = [m.athlete for m in members if m.athlete != self.me]
        self.contenders = []
        for i in range(0, len(ids), BATCH):
            chunk = ids[i:i + BATCH]
            self.contenders += s(lambda token, chunk=chunk: site.@@ll_athletes_get_many(«token, chunk»))
        return None

    def ranking(self):
        """The ranked contenders as (athlete, record) pairs, best first, and how many were hidden."""
        site, ranked, hidden = self.site, [], 0
        for a in self.contenders:
            try:
                records = self.s.every(
                    lambda token, cursor, who=a.id: site.@@ll_records_since(«token, who, self.since, cursor, PAGE»))
            except liftlog.Denied:
                hidden += 1
                continue
            ranked += [(a, r) for r in records if r.exercise == self.exercise]
        ranked.sort(key=lambda pair: (-pair[1].grams, pair[1].day, pair[0].id))
        return ranked, hidden

    def certificate(self, doc, handle, place, grams):
        """Builds and commits the certificate; raises the failure that ends it."""
        for build in range(1, TRIES + 1):
            b = self.docs.@@dw_begin(«doc»)
            try:
                b.@@dw_attr(«"who", handle»)
                b.@@dw_attr(«"place", str(place)»)
                b.@@dw_attr(«"grams", str(grams)»)
                b.@@dw_open_section(«f"Place {place}"»)
                b.@@dw_para(«f"{handle} lifted {grams} g"»)
                b.@@dw_close_section()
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
                    b.@@dw_commit()
                    return
                except docweave.Busy:
                    if attempt == TRIES:
                        b.@@dw_abandon()
                        raise

    def buy(self, parcel):
        """Quotes and buys the parcel's label; returns it with its price."""
        post = self.post
        quote = post.@@pp_get_quote(«parcel, self.carrier, self.service»)
        price = post.@@pp_quote_price(«quote»)
        if price > self.budget:
            raise TooDear()
        failed = 0
        while True:
            try:
                return post.@@pp_buy_label(«quote»), price
            except parcelpost.Retryable:
                failed += 1
                if failed == TRIES:
                    raise
            except parcelpost.Expired:
                quote = post.@@pp_get_quote(«parcel, self.carrier, self.service»)

    def tracking(self, label):
        return self.post.@@pp_label_tracking(«label»)

    def journal(self, doc, root, key, value):
        self.docs.@@dw_set_attr(«doc, root, key, value»)

    def ship(self, doc, root, journal, handle):
        """The medal's part of the winner's line."""
        post = self.post
        if "label" in journal:
            return f"sent {self.tracking('L' + journal['label'])}"
        to = self.addresses.get(handle)
        if to is None:
            return "noaddress"
        parcel = None
        if "parcel" in journal:
            parcel = "P" + journal["parcel"]
            try:
                status = post.@@pp_parcel_status(«parcel»)
            except parcelpost.NotFound:
                status = "cancelled"
            if status == "cancelled":
                parcel = None
            elif status != "created":
                # The label was bought, but the run stopped before journaling it.
                label = post.@@pp_parcel_label(«parcel»)
                self.journal(doc, root, "label", label[1:])
                self.shipped += 1
                return f"shipped {self.tracking(label)}"
        if parcel is None:
            weight, length, width, height = self.medal
            try:
                parcel = post.@@pp_create_parcel(«self.account, weight, length, width, height»)
            except parcelpost.Error as e:
                return f"unshipped {e.kind}"
            self.journal(doc, root, "parcel", parcel[1:])
        try:
            post.@@pp_set_route(«parcel, self.origin, to»)
            label, price = self.buy(parcel)
        except (parcelpost.Error, TooDear) as e:
            post.@@pp_cancel_parcel(«parcel»)
            self.docs.@@dw_del_attr(«doc, root, "parcel"»)
            return "unshipped " + (e.kind if isinstance(e, parcelpost.Error) else "dear")
        self.journal(doc, root, "label", label[1:])
        self.shipped += 1
        self.postage += price
        return f"shipped {self.tracking(label)}"

    def posted(self, record, text):
        """The id of a comment of yours with the text on the record, or None."""
        site = self.site
        comments = self.s.every(lambda token, cursor: site.@@ll_comments_list(«token, "record", record, cursor, PAGE»))
        for c in comments:
            if c.author == self.me and c.text == text:
                return c.id
        return None

    def comment(self, doc, root, journal, record, text):
        """The comment's part of the winner's line."""
        site = self.site
        if "comment" in journal:
            return f"comment {journal['comment']}"
        try:
            cid = self.posted(record, text)
            posts = 0
            while cid is None:
                try:
                    cid = self.s(lambda token: site.@@ll_comment_post(«token, "record", record, text»))
                except liftlog.Retryable:
                    posts += 1
                    # A lost answer may hide a comment that was posted after all.
                    cid = self.posted(record, text)
                    if cid is None and posts == TRIES:
                        raise
        except liftlog.Error as e:
            return f"uncommented {e.kind}"
        self.journal(doc, root, "comment", str(cid))
        self.noted += 1
        return f"comment {cid}"

    def winner(self, place, a, record):
        docs = self.docs
        doc = f"{self.prefix}{a.id}"
        head = f"{a.handle}: place {place} {record.grams} g doc {doc}"
        try:
            if docs.@@dw_exists(«doc»):
                made = "kept"
            else:
                self.certificate(doc, a.handle, place, record.grams)
                made = "made"
        except docweave.Error as e:
            return f"{head} {e.kind}"
        root = docs.@@dw_root(«doc»)
        journal = dict(docs.@@dw_attrs(«doc, root»))
        if journal.get("who") != a.handle:
            return f"{head} taken"
        ship = self.ship(doc, root, journal, a.handle)
        text = f"Place {place} in {self.lift}: {record.grams} g"
        note = self.comment(doc, root, journal, record.id, text)
        return f"{head} {made} {ship} {note}"

    def run(self):
        failed = self.setup()
        if failed:
            return [failed]
        ranked, hidden = self.ranking()
        out = [f"ranked {len(ranked)} hidden {hidden}"]
        winners = ranked[:self.winners]
        for place, (a, record) in enumerate(winners, 1):
            out.append(self.winner(place, a, record))
        try:
            balance = self.post.@@pp_balance(«self.account»)
        except parcelpost.Error as e:
            balance = e.kind
        out.append(f"awarded {len(winners)} shipped {self.shipped} postage {self.postage} noted {self.noted} "
                   f"balance {balance}")
        return out


def main():
    cfg, addresses = {}, {}
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if f and f[0] == "address":
            addresses.setdefault(f[1], f[2])
        elif f:
            cfg[f[0]] = f[1:]
    sys.stdout.write("".join(x + "\n" for x in Awards(cfg, addresses).run()))


main()
