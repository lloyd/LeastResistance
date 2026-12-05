import re
import sys

import liftlog


class Session:
    """Makes calls with a token, riding out the rate limit and expired tokens."""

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


def words(text):
    return {w.lower() for w in re.findall(r"[A-Za-z]+", text)}


class Moderator:
    def __init__(self, client, s):
        self.client, self.s = client, s
        self.me = s(lambda token: client.@@ll_whoami(«token»))

    def post(self, club, text, count):
        """Posts a club comment exactly once; count is how many the club had before."""
        client = self.client
        while True:
            try:
                self.s(lambda token: client.@@ll_comment_post(«token, "club", club, text»))
                return
            except liftlog.Retryable:
                # A lost answer still left the comment behind.
                if self.s(lambda token: client.@@ll_comments_count(«token, "club", club»)) > count:
                    return

    def comments(self, club):
        client, items, cursor = self.client, [], ""
        while True:
            page, cursor = self.s(lambda token, cursor=cursor: client.@@ll_comments_list(«token, "club", club, cursor, 50»))
            items += page
            if not cursor:
                return items

    def moderate(self, name, banned):
        client, s, me = self.client, self.s, self.me
        try:
            club = s(lambda token: client.@@ll_club_find(«token, name»)).id
        except (liftlog.NotFound, liftlog.Invalid):
            return [f"{name}: no such club"]
        try:
            role = s(lambda token: client.@@ll_club_role(«token, club, me»))
        except liftlog.NotFound:
            role = ""
        if role not in ("owner", "admin"):
            return [f"{name}: not a moderator"]
        comments = self.comments(club)
        bad = [k for k in comments if words(k.text) & banned]
        authors = sorted({k.author for k in bad})
        handles = {}
        for i in range(0, len(authors), 50):
            ids = authors[i:i + 50]
            handles.update((a.id, a.handle) for a in s(lambda token, ids=ids: client.@@ll_athletes_get_many(«token, ids»)))
        out, strikes = [], {}
        for k in bad:
            s(lambda token, k=k: client.@@ll_comment_delete(«token, k.id»))
            out.append(f"removed {k.id} by {handles[k.author]}")
            if k.author != me:
                strikes[k.author] = strikes.get(k.author, 0) + 1
        count = len(comments) - len(bad)
        warned = kicked = 0
        for a in sorted(strikes, key=lambda a: handles[a]):
            h = handles[a]
            if strikes[a] == 1:
                self.post(club, f"@{h} please keep it civil", count)
                count += 1
                warned += 1
                out.append(f"warned {h}")
                continue
            try:
                s(lambda token, a=a: client.@@ll_club_kick(«token, club, a»))
                kicked += 1
                out.append(f"kicked {h}")
            except liftlog.Denied:
                out.append(f"{h}: may not kick")
            except liftlog.NotFound:
                out.append(f"{h}: already gone")
        if bad:
            self.post(club, f"Moderated: {len(bad)} removed", count)
        out.append(f"{name}: {len(bad)} removed, {warned} warned, {kicked} kicked")
        return out


def main():
    lines = sys.stdin.read().splitlines()
    _, handle, password = lines[0].split()
    client = liftlog.connect()
    try:
        s = Session(client, handle, password)
    except liftlog.Denied:
        print("login denied")
        return
    mod = Moderator(client, s)
    out = []
    for line in lines[1:]:
        f = line.split()
        if len(f) >= 2 and f[0] == "moderate":
            out += mod.moderate(f[1], set(f[2:]))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
