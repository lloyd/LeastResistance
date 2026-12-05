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


ATTEMPTS = 3


class Broken(Exception):
    """The upload failed for good and must be aborted."""


def _begin(lib, c, s, day, title, key):
    lost = False
    while True:
        try:
            return s(c.ll_upload_begin, day, title, key)
        except lib.Retryable:
            lost = True
        except lib.Conflict:
            if not lost:
                raise
            ups, cursor = [], ""
            while True:
                page, cursor = s(c.ll_uploads_list, cursor, 50)
                ups += page
                if not cursor:
                    break
            return next(u.id for u in ups if u.key == key and u.state == "open")


def _add(lib, c, s, up, have, exercise, grams, reps):
    while True:
        try:
            return s(c.ll_upload_add, up, exercise, grams, reps)
        except lib.Retryable:
            if s(c.ll_upload_get, up).lines == have + 1:
                return have + 1
        except lib.Failed:
            raise Broken()


def _commit(lib, c, s, up):
    retried = False
    while True:
        try:
            return s(c.ll_upload_commit, up)
        except lib.Retryable:
            retried = True
        except lib.Conflict:
            if not retried:
                raise
            return s(c.ll_upload_get, up).workout
        except lib.Failed:
            raise Broken()


def _import(lib, c, s, day, title, key, lines):
    """The new workout's id, None if a line is invalid, or 0 if every attempt failed."""
    for _ in range(ATTEMPTS):
        up = _begin(lib, c, s, day, title, key)
        try:
            for i, (exercise, grams, reps) in enumerate(lines):
                _add(lib, c, s, up, i, exercise, grams, reps)
            return _commit(lib, c, s, up)
        except lib.Invalid:
            s(c.ll_upload_abort, up)
            return None
        except Broken:
            s(c.ll_upload_abort, up)
    return 0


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
    ups, cursor = [], ""
    while True:
        page, cursor = s(c.ll_uploads_list, cursor, 50)
        ups += page
        if not cursor:
            break
    for u in ups:
        if u.state != "committed":
            s(c.ll_upload_abort, u.id)
            out.append(f"aborted {u.id}")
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
            w = _import(lib, c, s, day, title, key, [(exercises[n], g, r) for n, g, r in sets])
        except lib.Invalid:
            w = None
        if w is None:
            out.append(f"{key}: invalid")
        elif w == 0:
            out.append(f"{key}: failed")
        else:
            out.append(f"{key}: imported as {w}")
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


def _leftovers(w, me, keys):
    """Uploads an earlier run of me left behind: open, failed and committed."""
    c, rng, tok = w.c, w.rng, w.tok[me]
    ids = sorted(w.exercises.values())
    for key in keys:
        try:
            up = c.ll_upload_begin(tok, rng.randint(0, 60), rng.choice(TITLES), key)
        except w.lib.Conflict:
            continue
        for _ in range(rng.randint(0, 3)):
            c.ll_upload_add(tok, up, rng.choice(ids), rng.randint(1, 80) * 2500, rng.randint(1, 10))
        r = rng.random()
        if r < 0.3:
            c._uploads[up].state = "failed"
        elif r < 0.5 and c._uploads[up].lines:
            c.ll_upload_commit(tok, up)


def _default():
    names = ["ann", "bo", "cy", "dee"]
    w = World(random.Random("c51-ll-recover"), names=names, exercises=6, workouts=(1, 3), days=(0, 40),
              sets=(1, 4), hidden=0.0, today=45)
    w.workout("ann", 20, 3, key="garmin-17")
    ex = sorted(w.exercises.values())
    tok = w.tok["ann"]
    up = w.c.ll_upload_begin(tok, 30, "Legs", "garmin-20")
    w.c.ll_upload_add(tok, up, ex[0], 100000, 5)
    up = w.c.ll_upload_begin(tok, 31, "Push", "garmin-21")
    w.c.ll_upload_add(tok, up, ex[1], 60000, 8)
    w.c._uploads[up].state = "failed"
    up = w.c.ll_upload_begin(tok, 19, "Pull", "garmin-16")
    w.c.ll_upload_add(tok, up, ex[2], 80000, 6)
    w.c.ll_upload_commit(tok, up)
    w.c.ll_upload_begin(w.tok["bo"], 32, "Easy", "garmin-20")
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text(["limit 5 9", "ttl 7", "fault begin 1 lost", "fault begin 3 retryable", "fault add 2 lost",
                        "fault add 4 retryable", "fault add 6 failed", "fault commit 1 lost",
                        "fault commit 2 retryable", "fault commit 3 failed", "fault commit 4 failed",
                        "fault commit 5 failed"])


def public():
    pw, ex = DEFAULT.pw, sorted(DEFAULT.exercises)
    return [
        _case(_lines([f"login ann {pw['ann']}", "workout garmin-17 20 Legs", f"set {ex[0]} 100000 5",
                      "workout garmin-20 30 Legs", f"set {ex[0]} 100000 5", f"set {ex[3]} 40000 10",
                      "workout garmin-21 31 Push", f"set {ex[1]} 60000 8", f"set {ex[1]} 62500 6",
                      "workout garmin-22 33 Pull", f"set {ex[2]} 80000 6"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "workout w1 30 Heavy", f"set {ex[3]} 140000 3", f"set {ex[3]} 140000 2",
                      f"set {ex[3]} 140000 1", "workout w2 31 Heavy", f"set {ex[4]} 90000 3",
                      "workout w3 32 Easy", f"set {ex[5]} 40000 10", "workout w4 33 Easy", f"set {ex[5]} 40000 10",
                      "workout w5 34 Easy", f"set {ex[1]} 1000001 1"]), FIXTURE),
        _case(_lines([f"login cy {pw['cy']}"] + [x for i in range(6) for x in (
            f"workout s{i} {40 + i} Volume", f"set {ex[i % 6]} {50000 + 2500 * i} 5", f"set {ex[i % 6]} 0 1")]),
            FIXTURE),
        _case(_lines([f"login ann {pw['ann']}", "workout garmin-16 19 Pull", f"set {ex[2]} 80000 6",
                      "workout garmin-20 30 Legs", "workout garmin-21 31 Push", "set zercher 1 1",
                      "workout garmin-23 34 Test", f"set {ex[0]} 1 1"]), FIXTURE),
        _case(_lines([f"login dee {pw['ann']}", "workout a 3 Test", f"set {ex[0]} 1 1"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        keys = [f"k-{100 + i}" for i in rng.sample(range(12), rng.randint(0, 3))]
        w, me = _world(rng, keys)
        _leftovers(w, me, [f"k-{100 + i}" for i in rng.sample(range(12), rng.randint(0, 4))])
        count = rng.randint(1, 8 if n < 40 else 25)
        pw = w.pw[me] + ("x" if rng.random() < 0.03 else "")
        lines = [f"login {me} {pw}"] + _workouts(rng, w, keys, count)
        kinds = rng.choice([["retryable", "lost", "failed"], ["lost"], ["failed", "lost"], ["failed"]])
        cases.append(_case(_lines(lines), w.text(_config(rng, kinds, count))))
    return cases
