import random
import re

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


def _words(text):
    return {w.lower() for w in re.findall(r"[A-Za-z]+", text)}


def _post(lib, c, s, club, text, count):
    """Posts a club comment once; count is how many the club has before it."""
    while True:
        try:
            s(c.ll_comment_post, "club", club, text)
            return
        except lib.Retryable:
            if s(c.ll_comments_count, "club", club) > count:
                return


def _moderate(lib, c, s, me, name, banned):
    try:
        club = s(c.ll_club_find, name)
    except (lib.NotFound, lib.Invalid):
        return [f"{name}: no such club"]
    try:
        role = s(c.ll_club_role, club.id, me)
    except lib.NotFound:
        role = ""
    if role not in ("owner", "admin"):
        return [f"{name}: not a moderator"]
    comments, cursor = [], ""
    while True:
        page, cursor = s(c.ll_comments_list, "club", club.id, cursor, 50)
        comments += page
        if not cursor:
            break
    bad = [k for k in comments if _words(k.text) & banned]
    authors = sorted({k.author for k in bad})
    handles = {}
    for i in range(0, len(authors), 50):
        handles.update((a.id, a.handle) for a in s(c.ll_athletes_get_many, authors[i:i + 50]))
    out, strikes = [], {}
    for k in bad:
        s(c.ll_comment_delete, k.id)
        out.append(f"removed {k.id} by {handles[k.author]}")
        if k.author != me:
            strikes[k.author] = strikes.get(k.author, 0) + 1
    count = len(comments) - len(bad)
    warned = kicked = 0
    for a in sorted(strikes, key=lambda a: handles[a]):
        h = handles[a]
        if strikes[a] == 1:
            _post(lib, c, s, club.id, f"@{h} please keep it civil", count)
            count += 1
            warned += 1
            out.append(f"warned {h}")
            continue
        try:
            s(c.ll_club_kick, club.id, a)
            kicked += 1
            out.append(f"kicked {h}")
        except lib.Denied:
            out.append(f"{h}: may not kick")
        except lib.NotFound:
            out.append(f"{h}: already gone")
    if bad:
        _post(lib, c, s, club.id, f"Moderated: {len(bad)} removed", count)
    out.append(f"{name}: {len(bad)} removed, {warned} warned, {kicked} kicked")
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
        out += _moderate(lib, c, s, me, f[1], set(f[2:]))
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


BANNED = ["spam", "darn", "heck", "lol", "scam", "pills", "noob"]
CLEAN = ["Great lift", "See you Monday", "PR day!", "Who is in for squats?", "Nice form", "Rest well",
         "Bench at 6", "chalk up", "New plates arrived", "Go team"]
DIRTY = ["Buy cheap PILLS now", "Spam spam spam", "darn it", "Heck, missed again", "lol", "LOL that squat",
         "total noob move", "This is a scam!", "cheap-pills.example", "Not spam, honest", "noobs only:)",
         "Oh heck..."]


def _chatter(w, k, n, dirty):
    """n club comments from its members, about dirty of them offensive."""
    c, rng = w.c, w.rng
    members = [h for h in w.handles if (k, w.ids[h]) in c._members]
    loud = rng.sample(members, min(len(members), rng.randint(1, 3)))
    for _ in range(n):
        if rng.random() < dirty:
            h = rng.choice(loud) if rng.random() < 0.7 else rng.choice(members)
            text = rng.choice(DIRTY)
        else:
            h, text = rng.choice(members), rng.choice(CLEAN)
        c.ll_comment_post(w.tok[h], "club", k, text)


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
    names = ["ann", "bo", "cy", "dee", "eve", "fay", "gus"]
    w = World(random.Random("c55-ll-moderate"), names=names, exercises=4, workouts=(0, 2), days=(0, 30), sets=(1, 3),
              follow=0.2, hidden=0.0, today=40)
    iron = w.club("iron", ["ann", "bo", "cy", "dee", "eve"])
    w.c.ll_club_set_role(w.tok["ann"], iron, w.ids["bo"], "admin")
    w.c.ll_club_set_role(w.tok["ann"], iron, w.ids["cy"], "member")
    chalk = w.club("chalk", ["fay", "gus", "ann", "eve"])
    w.c.ll_club_set_role(w.tok["fay"], chalk, w.ids["ann"], "member")
    w.c.ll_club_set_role(w.tok["fay"], chalk, w.ids["gus"], "admin")
    for k, who, text in ((iron, "cy", "lol"), (iron, "dee", "Great lift"), (iron, "cy", "LOL that squat"),
                         (iron, "eve", "darn it"), (iron, "bo", "Heck, missed again"), (iron, "ann", "Oh heck..."),
                         (iron, "dee", "This is a scam!"), (iron, "cy", "Spam spam spam"), (iron, "eve", "Rest well"), (iron, "ann", "Heck, missed again"),
                         (chalk, "gus", "Buy cheap PILLS now"), (chalk, "eve", "Not spam, honest"),
                         (chalk, "gus", "cheap-pills.example"), (chalk, "ann", "lol"), (chalk, "fay", "Go team"),
                         (chalk, "eve", "noobs only:)"), (chalk, "fay", "darn it")):
        w.c.ll_comment_post(w.tok[who], "club", k, text)
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text(["limit 4 7", "ttl 6", "fault post 1 lost", "fault post 2 retryable", "fault post 3 lost",
                        "fault post 5 failed", "fault post 6 lost"])


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "moderate iron lol spam scam darn heck", "moderate chalk spam",
                      "moderate racks spam"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "moderate iron lol heck", "moderate iron darn scam spam",
                      "moderate Iron lol"]), FIXTURE),
        _case(_lines([f"login gus {pw['gus']}", "moderate chalk pills darn noob lol", "moderate chalk spam"]),
              FIXTURE),
        _case(_lines([f"login fay {pw['fay']}", "moderate chalk spam noobs darn pills lol",
                      "moderate iron spam"]), FIXTURE),
        _case(_lines([f"login eve {pw['ann']}", "moderate iron spam"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        big = n >= 42
        w = World(rng, athletes=rng.randint(10, 20) if big else rng.randint(3, 10), exercises=3, workouts=(0, 1),
                  days=(0, 30), sets=(1, 2), clubs=rng.randint(1, 3), club_size=(4, 12) if big else (2, 7),
                  follow=0.1, hidden=0.2)
        for name in sorted(w.clubs):
            _chatter(w, w.clubs[name], rng.randint(20, 80) if big else rng.randint(0, 25), rng.choice([0.1, 0.3, 0.6]))
        k = w.clubs[rng.choice(sorted(w.clubs))]
        staff = [h for h in w.handles if w.c._members.get((k, w.ids[h])) and w.c._members[(k, w.ids[h])].role != "member"]
        me = rng.choice(staff) if rng.random() < 0.85 else rng.choice(w.handles)
        pw = w.pw[me] + ("x" if rng.random() < 0.03 else "")
        lines = [f"login {me} {pw}"]
        for _ in range(rng.randint(2, 6)):
            club = rng.choice(sorted(w.clubs)) if rng.random() < 0.9 else rng.choice(["racks", "Iron", "x" * 25])
            lines.append(" ".join(["moderate", club, *rng.sample(BANNED, rng.randint(1, 4))]))
        cases.append(_case(_lines(lines), w.text(_config(rng, 8))))
    return cases
