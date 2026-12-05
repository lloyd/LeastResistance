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


def kg(grams):
    return f"{grams // 1000}.{grams % 1000:03d}"


def _chunks(xs, n):
    return [xs[i:i + n] for i in range(0, len(xs), n)]


def _best(lib, c, tok, handle, first, last):
    head = f"{handle} {first}-{last}:"
    try:
        athlete = c.ll_athlete_find(tok, handle)
    except (lib.NotFound, lib.Invalid):
        return [f"{head} unknown"]
    workouts, cursor = [], ""
    try:
        while True:
            page, cursor = c.ll_workouts_list(tok, athlete.id, first, last, cursor, 50)
            workouts += page
            if not cursor:
                break
    except lib.Invalid:
        return [f"{head} bad range"]
    except lib.Denied:
        return [f"{head} private"]
    sets = []
    for ids in _chunks([w.id for w in workouts if w.sets > 0], 20):
        sets += c.ll_sets_for_workouts(tok, ids)
    names = {}
    for ids in _chunks(sorted({s.exercise for s in sets}), 50):
        names.update((e.id, e.name) for e in c.ll_exercises_get_many(tok, ids))
    best, count = {}, {}
    for s in sets:
        best[s.exercise] = max(best.get(s.exercise, (0, 0)), (s.grams, s.reps))
        count[s.exercise] = count.get(s.exercise, 0) + 1
    volume = sum(s.grams * s.reps for s in sets)
    out = [f"{head} {len(workouts)} workouts, {len(sets)} sets, {kg(volume)} kg"]
    for e in sorted(best, key=lambda e: names[e]):
        out.append(f"- {names[e]} {kg(best[e][0])} x {best[e][1]}, {count[e]} sets")
    return out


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
        _, who, first, last = line.split()
        out += _best(lib, c, tok, who, int(first), int(last))
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


def _world(rng, athletes, busy):
    w = World(rng, athletes=athletes, exercises=rng.randint(4, 12), workouts=(0, 12), days=(0, 120), sets=(0, 8),
              follow=0.3, hidden=0.35)
    for h in rng.sample(w.handles, busy):
        for _ in range(rng.randint(40, 90)):
            w.workout(h, rng.randint(30, 60), rng.randint(0, 5))
    return w


def _default():
    w = World(random.Random("c48-ll-best"), names=["ann", "bo", "cy", "dee", "eve", "fay"], exercises=8, workouts=(2, 8), days=(0, 60), sets=(0, 6),
              follow=0.3, hidden=0.0, today=64)
    for _ in range(60):
        w.workout("bo", w.rng.randint(20, 34), w.rng.randint(0, 4))
    w.c.ll_athlete_set_hidden(w.tok["fay"], True)
    w.c.ll_athlete_set_hidden(w.tok["cy"], True)
    if not w.c.ll_follows(w.tok["cy"], w.ids["cy"], w.ids["ann"]):
        w.c.ll_follow(w.tok["cy"], w.ids["ann"])
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "best ann 0 30", "best fay 0 60", "best gus 0 60"]), FIXTURE),
        _case(_lines([f"login ann {pw['ann']}", "best bo 20 34", "best bo 34 20", "best cy 0 100000"]), FIXTURE),
        _case(_lines([f"login dee {pw['dee']}", "best dee 0 100000", "best eve 10 10", "best eve 0 100001",
                      "best Eve 0 10"]), FIXTURE),
        _case(_lines([f"login fay {pw['fay']}", "best fay 0 60", "best cy 0 60", "best bo 0 19"]), FIXTURE),
        _case(_lines([f"login eve {pw['ann']}", "best ann 0 60"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        w = _world(rng, rng.randint(2, 10), rng.randint(0, 2) if n >= 10 else 0)
        me = rng.choice(w.handles)
        pw = w.pw[me] + ("x" if rng.random() < 0.04 else "")
        lines = [f"login {me} {pw}"]
        for _ in range(rng.randint(1, 10)):
            who = rng.choice(w.handles) if rng.random() < 0.9 else rng.choice(["ghost", "Ann", "x" * 25])
            a = rng.randint(0, 130)
            b = a + rng.randint(0, 40)
            r = rng.random()
            if r < 0.1:
                a, b = b + 1, a
            elif r < 0.15:
                b = rng.choice([100000, 100001, 250000])
            elif r < 0.25:
                a, b = 0, 100000
            lines.append(f"best {who} {a} {b}")
        cases.append(_case(_lines(lines), w.text()))
    return cases
