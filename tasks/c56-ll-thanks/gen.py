import random

from lr.libs import oracle

NAMES = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal", "ivy", "jo", "kim", "lou", "mo", "ned", "ola", "pat",
         "quin", "rae", "sol", "tess", "uli", "vic", "wren", "xia", "yan", "zoe"]
EXERCISES = [("squat", "legs"), ("bench", "chest"), ("deadlift", "back"), ("row", "back"), ("press", "shoulders"),
             ("curl", "arms"), ("lunge", "legs"), ("dip", "chest"), ("pullup", "back"), ("snatch", "full"),
             ("clean", "full"), ("carry", "core"), ("step_up", "legs"), ("shrug", "back")]
TITLES = ["Legs", "Push", "Pull", "Full", "Easy", "Heavy", "Test", "Volume", "Deload", "Am.Session"]
CLUBS = ["iron", "chalk", "barbell", "kettle", "plates", "racks", "lifters", "grip"]


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def handles(n):
    """n distinct handles: the plain names first, then numbered ones."""
    out = list(NAMES[:n])
    k = 2
    while len(out) < n:
        out += [f"{x}{k}" for x in NAMES[:n - len(out)]]
        k += 1
    return out


class World:
    """A random site, built by driving the oracle so that every record and
    count is one the library itself would produce. Tasks add to it through
    c and the tokens in tok, then take its fixture with text()."""

    def __init__(self, rng, athletes=6, exercises=8, workouts=(0, 6), days=(0, 60), sets=(1, 6), clubs=0,
                 club_size=(1, 6), follow=0.3, hidden=0.25, today=None, names=None):
        self.rng = rng
        self.today = today if today is not None else days[1] + rng.randint(0, 5)
        self.lib = oracle("liftlog", "")
        self.c = c = self.lib.connect()
        if names:
            self.handles = list(names)
        elif athletes <= len(NAMES):
            self.handles = sorted(rng.sample(NAMES, athletes))
        else:
            self.handles = handles(athletes)
        self.ids, self.tok, self.pw = {}, {}, {}
        for h in self.handles:
            self.pw[h] = f"{h}-pw{rng.randint(1, 99)}"
            self.ids[h] = c.ll_register(h, self.pw[h], h.capitalize())
            self.tok[h] = c.ll_login(h, self.pw[h])
        any_tok = self.tok[self.handles[0]]
        self.exercises = {}
        for name, group in rng.sample(EXERCISES, exercises):
            self.exercises[name] = c.ll_exercise_create(any_tok, name, group)
        for h in self.handles:
            for _ in range(rng.randint(*workouts)):
                self.workout(h, rng.randint(*days), rng.randint(*sets))
        self.clubs = {}
        for name in sorted(rng.sample(CLUBS, clubs)):
            members = rng.sample(self.handles, min(len(self.handles), rng.randint(*club_size)))
            self.club(name, members)
        for a in self.handles:
            for b in self.handles:
                if a != b and rng.random() < follow:
                    c.ll_follow(self.tok[a], self.ids[b])
        for h in self.handles:
            if rng.random() < hidden:
                c.ll_athlete_set_hidden(self.tok[h], True)

    def workout(self, h, day, nsets, key=""):
        c, rng = self.c, self.rng
        w = c.ll_workout_create(self.tok[h], day, self.rng.choice(TITLES))
        if key:
            c._workouts[w].key = key
        names = rng.sample(sorted(self.exercises), min(len(self.exercises), rng.randint(1, 3)))
        for _ in range(nsets):
            grams = rng.choice([rng.randint(4, 60) * 2500, rng.randint(1, 400) * 500, 0, 20000])
            c.ll_set_add(self.tok[h], w, self.exercises[rng.choice(names)], grams, rng.randint(1, 15))
        return w

    def club(self, name, members):
        c, rng = self.c, self.rng
        owner = members[0]
        c._today = rng.randint(0, self.today)
        k = c.ll_club_create(self.tok[owner], name, rng.random() < 0.5)
        for h in members[1:]:
            c._today = rng.randint(0, self.today)
            if not c._clubs[k].open:
                c.ll_club_invite(self.tok[owner], k, self.ids[h])
            c.ll_club_join(self.tok[h], k)
            if rng.random() < 0.2:
                c.ll_club_set_role(self.tok[owner], k, self.ids[h], "admin")
        c._today = self.today
        self.clubs[name] = k
        return k

    def text(self, config=()):
        return _lines([f"today {self.today}", *config]) + self.c._dump()




class Session:
    """Calls through a token, riding out the rate limit and expiry."""

    def __init__(self, lib, c, handle, password):
        self.lib, self.c, self.handle, self.password = lib, c, handle, password
        self.tok = c.ll_login(handle, password)

    def __call__(self, fn, *args):
        lib = self.lib
        while True:
            try:
                return fn(self.tok, *args)
            except lib.RateLimited:
                n = self(self.c.ll_retry_after)
                if n > 0:
                    self(self.c.ll_wait, n)
            except lib.Expired:
                self.tok = self.c.ll_login(self.handle, self.password)


def _pages(fn):
    items, cursor = [], ""
    while True:
        page, cursor = fn(cursor)
        items += page
        if not cursor:
            return items


def _comments(c, s, w):
    return _pages(lambda cur: s(c.ll_comments_list, "workout", w, cur, 50))


def _reply(lib, c, s, me, w, text):
    """Posts a reply exactly once and returns its id."""
    while True:
        try:
            return s(c.ll_comment_post, "workout", w, text)
        except lib.Retryable:
            found = [k.id for k in _comments(c, s, w) if k.author == me and k.text == text]
            if found:
                return found[0]


def _thank(lib, c, s, me, first, last):
    head = f"thank {first} {last}"
    try:
        workouts = _pages(lambda cur: s(c.ll_workouts_list, me, first, last, cur, 50))
    except lib.Invalid:
        return [f"{head}: bad range"]
    threads = [(w.id, _comments(c, s, w.id)) for w in workouts]
    authors = sorted({k.author for _, ks in threads for k in ks if k.author != me})
    handles = {}
    for i in range(0, len(authors), 50):
        handles.update((a.id, a.handle) for a in s(c.ll_athletes_get_many, authors[i:i + 50]))
    out, replied, removed = [], 0, 0
    for w, ks in threads:
        want = {f"thanks @{handles[k.author]} re #{k.id}": k.id for k in ks if k.author != me}
        kept = set()
        for k in ks:
            if k.author != me or not k.text.startswith("thanks @"):
                continue
            if k.text in want and k.text not in kept:
                kept.add(k.text)
                continue
            s(c.ll_comment_delete, k.id)
            removed += 1
            out.append(f"removed {k.id}")
        for text, target in want.items():
            if text in kept:
                continue
            rid = _reply(lib, c, s, me, w, text)
            replied += 1
            out.append(f"reply {rid} to {target}")
    out.append(f"{head}: {replied} replied, {removed} removed")
    return out


def solve(case):
    lib = oracle("liftlog", case["fixtures"]["liftlog"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, handle, password = lines[0].split()
    try:
        s = Session(lib, c, handle, password)
    except lib.Denied:
        return {"stdout": "login denied\n", "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}
    me = s(c.ll_whoami)
    out = []
    for line in lines[1:]:
        f = line.split()
        out += _thank(lib, c, s, me, int(f[1]), int(f[2]))
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


NOTES = ["Strong!", "Nice work", "Big numbers", "Easy day?", "Looks heavy", "Good form", "thanks @you", "Respect"]


def _chatter(w, me, n, mess):
    """n comments by others on me's workouts, the replies an earlier run left
    (about mess of them duplicated or gone stale) and some notes of me's own."""
    c, rng = w.c, w.rng
    tok = w.tok[me]
    mine = sorted(k for k, x in c._workouts.items() if x.athlete == w.ids[me])
    others = [h for h in w.handles if h != me]
    if not mine or not others:
        return
    posted = []
    for _ in range(n):
        wk, h = rng.choice(mine), rng.choice(others)
        k = c.ll_comment_post(w.tok[h], "workout", wk, rng.choice(NOTES))
        posted.append((wk, h, k))
        r = rng.random()
        if r < 0.4:
            c.ll_comment_post(tok, "workout", wk, f"thanks @{h} re #{k}")
            if rng.random() < mess:
                c.ll_comment_post(tok, "workout", wk, f"thanks @{h} re #{k}")
        elif r < 0.5:
            c.ll_comment_post(tok, "workout", wk, rng.choice(["Cheers", "thanks all", "Felt good"]))
    for wk, h, k in rng.sample(posted, min(len(posted), int(len(posted) * mess))):
        r = rng.random()
        if r < 0.4:
            c.ll_comment_delete(tok, k)
        elif r < 0.7:
            c.ll_comment_post(tok, "workout", rng.choice(mine), f"thanks @{h} re #{k}")
        else:
            c.ll_comment_post(tok, "workout", wk, f"thanks @{rng.choice(w.handles)} re #{k}")


def _faults(rng, most):
    out = []
    for k in sorted(rng.sample(range(1, most + 1), rng.randint(1, most // 2 + 1))):
        out.append(f"fault post {k} {rng.choice(['retryable', 'lost', 'lost', 'failed'])}")
    return out


def _config(rng, most):
    out = []
    if rng.random() < 0.7:
        out.append(f"limit {rng.randint(2, 6)} {rng.randint(6, 12)}")
    if rng.random() < 0.6:
        out.append(f"ttl {rng.randint(3, 9)}")
    return out + _faults(rng, most)


def _default():
    w = World(random.Random("c56-ll-thanks"), names=["ann", "bo", "cy", "dee"], exercises=4, workouts=(2, 4),
              days=(0, 30), sets=(1, 3), follow=0.0, hidden=0.0, today=40)
    _chatter(w, "ann", 10, 0.3)
    _chatter(w, "bo", 4, 0.0)
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text(["limit 4 7", "ttl 6", "fault post 1 lost", "fault post 2 retryable", "fault post 3 lost",
                        "fault post 4 failed", "fault post 6 lost"])


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "thank 0 30", "thank 0 30"]), FIXTURE),
        _case(_lines([f"login ann {pw['ann']}", "thank 0 12", "thank 13 100000", "thank 20 10"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "thank 0 100001", "thank 0 30"]), FIXTURE),
        _case(_lines([f"login cy {pw['cy']}", "thank 0 30"]), FIXTURE),
        _case(_lines([f"login ann {pw['bo']}", "thank 0 30"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        big = n >= 42
        w = World(rng, athletes=rng.randint(2, 8), exercises=3, workouts=(1, 8) if big else (0, 5),
                  days=(0, 120), sets=(1, 2), follow=0.2, hidden=0.0)
        me = rng.choice(w.handles)
        for _ in range(rng.randint(40, 70) if big else 0):
            w.workout(me, rng.randint(0, 120), 1)
        _chatter(w, me, rng.randint(30, 80) if big else rng.randint(0, 25), rng.choice([0.0, 0.2, 0.5]))
        for h in rng.sample(w.handles, rng.randint(0, 2)):
            if h != me:
                w.c.ll_athlete_set_hidden(w.tok[h], True)
        pw = w.pw[me] + ("x" if rng.random() < 0.03 else "")
        lines = [f"login {me} {pw}"]
        for _ in range(rng.randint(1, 4)):
            a = rng.randint(0, 120)
            b = a + rng.randint(0, 60)
            r = rng.random()
            if r < 0.08:
                a, b = b + 1, a
            elif r < 0.12:
                b = 100001
            elif r < 0.3:
                a, b = 0, 100000
            lines.append(f"thank {a} {b}")
        cases.append(_case(_lines(lines), w.text(_config(rng, 10))))
    return cases
