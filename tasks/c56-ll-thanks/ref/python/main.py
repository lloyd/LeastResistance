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


class Thanker:
    def __init__(self, client, s):
        self.client, self.s = client, s
        self.me = s(lambda token: client.@@ll_whoami(«token»))

    def pages(self, fetch):
        items, cursor = [], ""
        while True:
            page, cursor = self.s(lambda token, cursor=cursor: fetch(token, cursor))
            items += page
            if not cursor:
                return items

    def comments(self, workout):
        client = self.client
        return self.pages(lambda token, cursor: client.@@ll_comments_list(«token, "workout", workout, cursor, 50»))

    def reply(self, workout, text):
        """Posts a reply exactly once and returns its id."""
        client = self.client
        while True:
            try:
                return self.s(lambda token: client.@@ll_comment_post(«token, "workout", workout, text»))
            except liftlog.Retryable:
                # A lost answer still left the reply behind.
                found = [k.id for k in self.comments(workout) if k.author == self.me and k.text == text]
                if found:
                    return found[0]

    def thank(self, first, last):
        client, s, me = self.client, self.s, self.me
        head = f"thank {first} {last}"
        try:
            workouts = self.pages(lambda token, cursor: client.@@ll_workouts_list(«token, me, first, last, cursor, 50»))
        except liftlog.Invalid:
            return [f"{head}: bad range"]
        threads = [(w.id, self.comments(w.id)) for w in workouts]
        authors = sorted({k.author for _, ks in threads for k in ks if k.author != me})
        handles = {}
        for i in range(0, len(authors), 50):
            ids = authors[i:i + 50]
            handles.update((a.id, a.handle) for a in s(lambda token, ids=ids: client.@@ll_athletes_get_many(«token, ids»)))
        out, replied, removed = [], 0, 0
        for workout, ks in threads:
            want = {f"thanks @{handles[k.author]} re #{k.id}": k.id for k in ks if k.author != me}
            kept = set()
            for k in ks:
                if k.author != me or not k.text.startswith("thanks @"):
                    continue
                if k.text in want and k.text not in kept:
                    kept.add(k.text)
                    continue
                s(lambda token, k=k: client.@@ll_comment_delete(«token, k.id»))
                removed += 1
                out.append(f"removed {k.id}")
            for text, target in want.items():
                if text not in kept:
                    out.append(f"reply {self.reply(workout, text)} to {target}")
                    replied += 1
        out.append(f"{head}: {replied} replied, {removed} removed")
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
    th = Thanker(client, s)
    out = []
    for line in lines[1:]:
        f = line.split()
        if len(f) == 3 and f[0] == "thank":
            out += th.thank(int(f[1]), int(f[2]))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
