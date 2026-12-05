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
    """Calls through a token, riding out the rate limit, expiry and, in this
    task, trouble that never takes effect."""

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
            except lib.Retryable:
                pass


def parse(lines):
    """The workouts of an import: (key, day, title, [(exercise, grams, reps)])."""
    out = []
    for line in lines:
        f = line.split()
        if f[0] == "workout":
            out.append((f[1], int(f[2]), f[3], []))
        elif f[0] == "set" and out:
            out[-1][3].append((f[1], int(f[2]), int(f[3])))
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
    out, exercises, imported = [], {}, 0
    for key, day, title, sets in parse(lines[1:]):
        try:
            out.append(f"{key}: exists as {s(c.ll_workout_find, me, key).id}")
            continue
        except lib.Invalid:
            out.append(f"{key}: invalid")
            continue
        except lib.NotFound:
            pass
        if not sets:
            out.append(f"{key}: empty")
            continue
        unknown = None
        for name, _, _ in sets:
            if name not in exercises:
                try:
                    exercises[name] = s(c.ll_exercise_find, name).id
                except (lib.NotFound, lib.Invalid):
                    exercises[name] = None
            if exercises[name] is None:
                unknown = name
                break
        if unknown:
            out.append(f"{key}: unknown exercise {unknown}")
            continue
        try:
            up = s(c.ll_upload_begin, day, title, key)
        except lib.Invalid:
            out.append(f"{key}: invalid")
            continue
        try:
            for name, grams, reps in sets:
                s(c.ll_upload_add, up, exercises[name], grams, reps)
        except lib.Invalid:
            s(c.ll_upload_abort, up)
            out.append(f"{key}: invalid")
            continue
        out.append(f"{key}: imported as {s(c.ll_upload_commit, up)}")
        imported += 1
    out.append(f"imported {imported}")
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


def _faults(rng, kinds, most):
    out = []
    for op, n in (("begin", most), ("add", most * 4), ("commit", most)):
        for k in sorted(rng.sample(range(1, n + 1), rng.randint(0, max(1, n // 3)))):
            out.append(f"fault {op} {k} {rng.choice(kinds)}")
    return out


def _world(rng, me_keys):
    w = World(rng, athletes=rng.randint(2, 6), exercises=rng.randint(3, 10), workouts=(0, 3), days=(0, 60),
              sets=(1, 4))
    me = rng.choice(w.handles)
    for k in me_keys:
        w.workout(me, rng.randint(0, 60), rng.randint(1, 3), key=k)
    other = rng.choice(w.handles)
    if other != me:
        w.workout(other, rng.randint(0, 60), 2, key=me_keys[0] if me_keys else "k-0")
    return w, me


def _config(rng, kinds, most):
    out = []
    if rng.random() < 0.7:
        out.append(f"limit {rng.randint(2, 6)} {rng.randint(6, 12)}")
    if rng.random() < 0.6:
        out.append(f"ttl {rng.randint(3, 9)}")
    return out + _faults(rng, kinds, most)


def _workouts(rng, w, keys, n, unknown=("zercher", "Squat", "yoke")):
    names = sorted(w.exercises)
    lines = []
    for i in range(n):
        r = rng.random()
        key = rng.choice(keys) if keys and r < 0.15 else f"k-{100 + i}"
        if r > 0.97:
            key = rng.choice(["k/1", "x" * 33])
        day, title = rng.randint(0, 90), rng.choice(TITLES)
        r = rng.random()
        if r < 0.04:
            day = 100001
        elif r < 0.08:
            title = rng.choice(["x" * 33, "a/b"])
        lines.append(f"workout {key} {day} {title}")
        for _ in range(rng.choice([0] + [rng.randint(1, 6)] * 9)):
            name = rng.choice(names) if rng.random() < 0.95 else rng.choice(unknown)
            grams, reps = rng.randint(0, 120) * 2500, rng.randint(1, 12)
            r = rng.random()
            if r < 0.03:
                grams = rng.choice([-2500, 1000001])
            elif r < 0.06:
                reps = rng.choice([0, 1001])
            lines.append(f"set {name} {grams} {reps}")
    return lines


def _default():
    names = ["ann", "bo", "cy", "dee"]
    w = World(random.Random("c50-ll-import"), names=names, exercises=6, workouts=(1, 3), days=(0, 40), sets=(1, 4),
              hidden=0.0, today=45)
    w.workout("ann", 20, 3, key="garmin-17")
    w.workout("bo", 21, 2, key="garmin-18")
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text(["limit 4 8", "ttl 6", "fault begin 2 retryable", "fault add 3 retryable",
                        "fault commit 1 retryable"])


def public():
    pw, ex = DEFAULT.pw, sorted(DEFAULT.exercises)
    return [
        _case(_lines([f"login ann {pw['ann']}", "workout garmin-17 20 Legs", f"set {ex[0]} 100000 5",
                      "workout garmin-18 21 Push", f"set {ex[1]} 60000 8", f"set {ex[1]} 62500 6",
                      f"set {ex[2]} 20000 12", "workout garmin-19 22 Pull"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "workout w1 30 Heavy", f"set {ex[3]} 140000 3", "set zercher 80000 5",
                      "workout w2 30 Heavy", f"set {ex[3]} 140000 3", f"set {ex[4]} 1000001 1",
                      "workout w3 100001 Easy", f"set {ex[3]} 40000 10", "workout w4 31 Easy",
                      f"set {ex[3]} 40000 10", f"set {ex[5]} 0 30"]), FIXTURE),
        _case(_lines([f"login cy {pw['cy']}"] + [x for i in range(6) for x in (
            f"workout s{i} {40 + i} Volume", f"set {ex[i % 6]} {50000 + 2500 * i} 5", f"set {ex[i % 6]} 0 1")]),
            FIXTURE),
        _case(_lines([f"login dee {pw['dee']}", "workout k/1 3 Test", f"set {ex[0]} 1 1", "workout a 3 Test",
                      f"set {ex[0]} 1 1", "workout a 4 Test", f"set {ex[0]} 1 1", "workout b 5 x/y",
                      f"set {ex[0]} 1 1"]), FIXTURE),
        _case(_lines([f"login ann {pw['bo']}", "workout a 3 Test", f"set {ex[0]} 1 1"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(45):
        keys = [f"k-{100 + i}" for i in rng.sample(range(12), rng.randint(0, 3))]
        w, me = _world(rng, keys)
        count = rng.randint(1, 8 if n < 35 else 25)
        pw = w.pw[me] + ("x" if rng.random() < 0.03 else "")
        lines = [f"login {me} {pw}"] + _workouts(rng, w, keys, count)
        cases.append(_case(_lines(lines), w.text(_config(rng, ["retryable"], count))))
    return cases
