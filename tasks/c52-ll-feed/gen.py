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


def _digest(c, tok, day):
    workouts, cursor = [], ""
    while True:
        page, cursor = c.ll_feed(tok, cursor, 50)
        workouts += [w for w in page if w.day >= day]
        if not cursor or page[-1].day < day:
            break
    sets = []
    for ids in _chunks([w.id for w in workouts if w.sets > 0], 20):
        sets += c.ll_sets_for_workouts(tok, ids)
    handles, names = {}, {}
    for ids in _chunks(sorted({w.athlete for w in workouts}), 50):
        handles.update((a.id, a.handle) for a in c.ll_athletes_get_many(tok, ids))
    for ids in _chunks(sorted({s.exercise for s in sets}), 50):
        names.update((e.id, e.name) for e in c.ll_exercises_get_many(tok, ids))
    owner = {w.id: w.athlete for w in workouts}
    count, nsets, volume, best = {}, {}, {}, {}
    for w in workouts:
        count[w.athlete] = count.get(w.athlete, 0) + 1
    for s in sets:
        a = owner[s.workout]
        nsets[a] = nsets.get(a, 0) + 1
        volume[a] = volume.get(a, 0) + s.grams * s.reps
        key = (s.grams, s.reps, -s.id)
        if a not in best or key > best[a][0]:
            best[a] = (key, s)
    out = [f"digest {day}: {len(workouts)} workouts from {len(count)} athletes"]
    for a in sorted(count, key=lambda a: (-volume.get(a, 0), handles[a])):
        line = f"{handles[a]} {count[a]} workouts, {nsets.get(a, 0)} sets, {kg(volume.get(a, 0))} kg"
        if a in best:
            s = best[a][1]
            line += f", best {names[s.exercise]} {kg(s.grams)} x {s.reps}"
        out.append(line)
    return out


def solve(case):
    lib = oracle("liftlog", case["fixtures"]["liftlog"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, handle, password = lines[0].split()
    try:
        tok = c.ll_login(handle, password)
    except lib.Denied:
        return {"stdout": "login denied\n", "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}
    out = []
    for line in lines[1:]:
        out += _digest(c, tok, int(line.split()[1]))
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


def _default():
    names = ["ann", "bo", "cy", "dee", "eve", "fay", "gus"]
    w = World(random.Random("c52-ll-feed"), names=names, exercises=7, workouts=(2, 6), days=(0, 40), sets=(0, 5),
              follow=0.0, hidden=0.0, today=44)
    for _ in range(70):
        w.workout("eve", w.rng.randint(30, 40), w.rng.randint(1, 3))
    for a, bs in (("ann", "bo cy eve fay"), ("bo", "ann eve"), ("cy", "dee"), ("dee", "fay"), ("fay", "ann cy dee gus")):
        for b in bs.split():
            w.c.ll_follow(w.tok[a], w.ids[b])
    w.c.ll_athlete_set_hidden(w.tok["cy"], True)
    w.c.ll_athlete_set_hidden(w.tok["dee"], True)
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "digest 30", "digest 100000"]), FIXTURE),
        _case(_lines([f"login fay {pw['fay']}", "digest 0", "digest 30"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "digest 39", "digest 20", "digest 41"]), FIXTURE),
        _case(_lines([f"login gus {pw['gus']}", "digest 0"]), FIXTURE),
        _case(_lines([f"login cy {pw['ann']}", "digest 0"]), FIXTURE),
    ]


def _long_feed(rng):
    """Many followed athletes with long histories, asked mostly about the last few
    days: a run that reads the whole feed or looks things up one by one pays for it."""
    w = World(rng, athletes=rng.randint(25, 45), exercises=rng.randint(10, 14), workouts=(10, 20), days=(0, 400),
              sets=(0, 3), follow=0.0, hidden=0.15)
    me = rng.choice(w.handles)
    for h in w.handles:
        if h != me and rng.random() < 0.8:
            w.c.ll_follow(w.tok[me], w.ids[h])
    lines = [f"login {me} {w.pw[me]}"]
    for _ in range(rng.randint(2, 6)):
        r = rng.random()
        if r < 0.85:
            day = w.today - rng.randint(20, 60)
        elif r < 0.95:
            day = rng.choice([w.today + 1, 100000])
        else:
            day = rng.randint(0, w.today)
        lines.append(f"digest {day}")
    return _case(_lines(lines), w.text())


def hidden(rng):
    cases = []
    for n in range(40):
        if n >= 6:
            cases.append(_long_feed(rng))
            continue
        w = World(rng, athletes=rng.randint(2, 10), exercises=rng.randint(3, 14), workouts=(0, 6), days=(0, 120),
                  sets=(0, 6), follow=0.4, hidden=0.3)
        for h in rng.sample(w.handles, rng.randint(0, 2)):
            for _ in range(rng.randint(20, 60)):
                w.workout(h, rng.randint(80, 120), rng.randint(0, 4))
        me = rng.choice(w.handles)
        pw = w.pw[me] + ("x" if rng.random() < 0.04 else "")
        lines = [f"login {me} {pw}"]
        for _ in range(rng.randint(1, 6)):
            lines.append(f"digest {rng.choice([0, rng.randint(0, 125), rng.randint(90, 125), 100000])}")
        cases.append(_case(_lines(lines), w.text()))
    return cases
