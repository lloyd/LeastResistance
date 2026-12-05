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


RANK = {"owner": 0, "admin": 1, "member": 2}


def solve(case):
    lib = oracle("liftlog", case["fixtures"]["liftlog"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, handle, password = lines[0].split()
    out = []
    try:
        tok = c.ll_login(handle, password)
    except lib.Denied:
        tok = None
        out.append("login denied")
    for line in lines[1:] if tok else []:
        name = line.split()[1]
        try:
            club = c.ll_club_find(tok, name)
        except (lib.NotFound, lib.Invalid):
            out.append(f"{name}: no such club")
            continue
        rows, cursor = [], ""
        while True:
            members, cursor = c.ll_club_members(tok, club.id, cursor, 50)
            who = {a.id: a.handle for a in c.ll_athletes_get_many(tok, [m.athlete for m in members])}
            rows += [(RANK[m.role], who[m.athlete], m.role, m.since) for m in members]
            if not cursor:
                break
        out.append(f"{name}: {len(rows)}")
        out += [f"{role} {h} {since}" for _, h, role, since in sorted(rows)]
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


def _default():
    w = World(random.Random("c47-ll-roster"), athletes=70, exercises=4, workouts=(0, 1), follow=0.02, today=90)
    w.club("iron", w.handles[3:65])
    w.club("chalk", ["eve", "bo", "ivy2", "dee", "ann3"])
    w.club("grip", ["zoe"])
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "club chalk", "club grip", "club racks"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "club iron"]), FIXTURE),
        _case(_lines([f"login cy {pw['cy']}x", "club chalk"]), FIXTURE),
        _case(_lines([f"login zoe {pw['zoe']}", "club Chalk", "club grip", "club grip", "club " + "c" * 25,
                      "club chalk"]), FIXTURE),
        _case(_lines([f"login nobody {pw['ann']}", "club iron"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        big = n >= 30
        w = World(rng, athletes=rng.randint(60, 160) if big else rng.randint(2, 26), exercises=2, workouts=(0, 1),
                  follow=0.01, clubs=0)
        names = sorted(rng.sample(CLUBS, rng.randint(1, 5)))
        for name in names:
            size = rng.randint(40, len(w.handles)) if big and rng.random() < 0.6 else rng.randint(1, 12)
            w.club(name, rng.sample(w.handles, min(size, len(w.handles))))
        me = rng.choice(w.handles)
        pw = w.pw[me]
        r = rng.random()
        if r < 0.05:
            pw += "x"
        elif r < 0.08:
            me = "ghost"
        lines = [f"login {me} {pw}"]
        for _ in range(rng.randint(1, 8)):
            r = rng.random()
            if r < 0.75:
                lines.append(f"club {rng.choice(names)}")
            elif r < 0.9:
                lines.append(f"club {rng.choice(CLUBS)}")
            else:
                lines.append(f"club {rng.choice(['Iron', 'no-club', 'x' * 25, 'a.b'])}")
        cases.append(_case(_lines(lines), w.text()))
    return cases
