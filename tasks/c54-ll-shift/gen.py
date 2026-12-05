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


TAGS = ["legs", "push", "pull", "pr", "deload", "heavy", "easy", "comp", "test", "am", "pm", "gym", "home"]
MAX_DAY = 100000


def _pages(fn):
    items, cursor = [], ""
    while True:
        page, cursor = fn(cursor)
        items += page
        if not cursor:
            return items


def _shift(lib, c, tok, me, first, last, n):
    head = f"shift {first} {last} {n}"
    try:
        todo = _pages(lambda cur: c.ll_workouts_list(tok, me, first, last, cur, 50))
    except lib.Invalid:
        return [f"{head}: bad range"]
    lo, hi = max(0, first + n), min(MAX_DAY, last + n)
    day = {w.id: w.day for w in todo}
    title = {w.id: w.title for w in todo}
    if lo <= hi:
        for w in _pages(lambda cur: c.ll_workouts_list(tok, me, lo, hi, cur, 50)):
            day[w.id], title[w.id] = w.day, w.title
    todo.sort(key=lambda w: (w.day, w.id), reverse=n > 0)
    out, moved = [], 0
    for w in todo:
        to = w.day + n
        if not 0 <= to <= MAX_DAY:
            out.append(f"kept {w.id}: bad day")
            continue
        clash = sorted(k for k in day if k != w.id and day[k] == to and title[k] == w.title)
        if clash:
            out.append(f"kept {w.id}: clash with {clash[0]}")
            continue
        c.ll_workout_move(tok, w.id, to)
        day[w.id] = to
        moved += 1
        out.append(f"moved {w.id} {w.day} to {to}")
    out.append(f"{head}: {moved} moved, {len(todo) - moved} kept")
    return out


def _tags(lib, c, tok, me, key, tags):
    try:
        w = c.ll_workout_find(tok, me, key)
    except (lib.NotFound, lib.Invalid):
        return [f"{key}: no such workout"]
    want = set(tags)
    if len(want) > 8:
        return [f"{key}: too many tags"]
    have = set(c.ll_workout_tags(tok, w.id))
    changes = []
    for t in sorted(have - want):
        c.ll_workout_untag(tok, w.id, t)
        changes.append(f"-{t}")
    for t in sorted(want - have):
        c.ll_workout_tag(tok, w.id, t)
        changes.append(f"+{t}")
    return [f"{key}: {' '.join(changes) if changes else 'unchanged'}"]


def _retag(lib, c, tok, me, old, new):
    tagged = _pages(lambda cur: c.ll_workouts_tagged(tok, me, old, cur, 50))
    for w in tagged:
        c.ll_workout_untag(tok, w.id, old)
        try:
            c.ll_workout_tag(tok, w.id, new)
        except lib.Conflict:
            pass
    return [f"retag {old} {new}: {len(tagged)} workouts"]


def solve(case):
    lib = oracle("liftlog", case["fixtures"]["liftlog"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, handle, password = lines[0].split()
    try:
        tok = c.ll_login(handle, password)
    except lib.Denied:
        return {"stdout": "login denied\n", "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}
    me = c.ll_whoami(tok)
    out = []
    for line in lines[1:]:
        f = line.split()
        if f[0] == "shift":
            out += _shift(lib, c, tok, me, int(f[1]), int(f[2]), int(f[3]))
        elif f[0] == "tags":
            out += _tags(lib, c, tok, me, f[1], f[2:])
        else:
            out += _retag(lib, c, tok, me, f[1], f[2])
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


def _mine(w, me, n, days, titles):
    """Gives me n keyed workouts with a few titles, so that shifts clash, and tags them."""
    rng, c = w.rng, w.c
    for i in range(n):
        k = w.workout(me, rng.randint(*days), rng.randint(0, 3), key=f"w-{i + 1}")
        c._workouts[k].title = rng.choice(titles)
        for t in rng.sample(TAGS, rng.choice([0, 1, 2, 3, 8, rng.randint(0, 8)])):
            c.ll_workout_tag(w.tok[me], k, t)


def _default():
    w = World(random.Random("c54-ll-shift"), names=["ann", "bo", "cy"], exercises=5, workouts=(1, 3),
              days=(0, 30), sets=(1, 3), follow=0.3, hidden=0.0, today=40)
    _mine(w, "ann", 14, (10, 24), ["Legs", "Push", "Pull"])
    for k in sorted(w.c._workouts):
        if w.c._workouts[k].athlete == w.ids["bo"]:
            w.c.ll_workout_tag(w.tok["bo"], k, "legs")
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "shift 10 14 3", "tags w-3 pr legs", "tags w-9 am", "retag legs leg"]),
              FIXTURE),
        _case(_lines([f"login ann {pw['ann']}", "shift 18 24 -4", "tags w-15 pr", "shift 5 4 1",
                      "tags w-2 a b c d e f g h i", "retag heavy pr"]), FIXTURE),
        _case(_lines([f"login ann {pw['ann']}", "retag pr push", "tags w-7 pm home push", "shift 0 100000 -12"]),
              FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "retag legs pull", "shift 0 30 99990", "tags w-1 legs",
                      "shift 0 100001 1"]), FIXTURE),
        _case(_lines([f"login ann {pw['bo']}", "shift 0 10 1"]), FIXTURE),
    ]


def _touch_up(rng, w, key):
    """A `tags` line that keeps most of the workout's tags as they are now."""
    k = next(k for k, x in w.c._workouts.items() if x.key == key)
    tags = sorted(t for x, t in w.c._tags if x == k)
    r = rng.random()
    if r < 0.3 and tags:
        tags.remove(rng.choice(tags))
    elif r < 0.6 and len(tags) < 8:
        tags.append(rng.choice(TAGS))
    elif r < 0.8 and tags:
        tags[rng.randrange(len(tags))] = rng.choice(TAGS)
    tags += rng.sample(tags, min(len(tags), rng.choice([0, 0, 1, 2])))
    rng.shuffle(tags)
    return " ".join(["tags", key, *tags])


def _heavy(rng, kind):
    """Cases where a careless run pays far more than a careful one: long runs of
    days with few workouts (per-day reads), or days crowded with one title (a
    read per clash check) and well-tagged workouts that change little (calls
    for tags that stay)."""
    days = (0, 60) if kind == "crowded" else (0, 400)
    w = World(rng, athletes=rng.randint(1, 4), exercises=rng.randint(3, 8), workouts=(0, 4), days=days,
              sets=(1, 3), follow=0.3, hidden=0.2)
    me = rng.choice(w.handles)
    count = rng.randint(120, 200) if kind == "crowded" else rng.randint(60, 200)
    titles = rng.sample(TITLES, 1 if kind == "crowded" else rng.randint(1, 3))
    _mine(w, me, count, days, titles)
    if kind == "crowded":
        for k, x in w.c._workouts.items():
            if x.key and rng.random() < 0.7:
                for t in rng.sample(TAGS, 8):
                    if sum(1 for y in w.c._tags if y[0] == k) < 8 and (k, t) not in w.c._tags:
                        w.c.ll_workout_tag(w.tok[me], k, t)
    pw = w.pw[me] + ("x" if rng.random() < 0.03 else "")
    lines = [f"login {me} {pw}"]
    share = 0.7 if kind == "sparse" else 0.4
    for _ in range(rng.randint(6, 14)):
        r = rng.random()
        if r < share:
            if kind == "crowded":
                a = rng.randint(0, 50)
                b = a + rng.randint(5, 20)
                step = rng.choice([-1, 1]) * rng.choice([1, 1, 2, 3])
            else:
                a = rng.randint(0, 300)
                b = a + rng.randint(40, 160)
                step = rng.choice([-1, 1]) * rng.choice([1, 2, 3, 7, rng.randint(1, 40)])
            if rng.random() < 0.05:
                a, b = b + 1, a
            lines.append(f"shift {a} {b} {step}")
        elif kind == "crowded" or r < 0.92:
            if rng.random() < 0.95:
                lines.append(_touch_up(rng, w, f"w-{rng.randint(1, count)}"))
            else:
                lines.append(f"tags w-{count + 1} pr")
        else:
            old, new = rng.sample(TAGS + ["zz"], 2)
            lines.append(f"retag {old} {new}")
    return _case(_lines(lines), w.text())


def hidden(rng):
    cases = []
    for n in range(50):
        if n >= 10:
            cases.append(_heavy(rng, "sparse" if n % 4 == 0 else "crowded"))
            continue
        big = n >= 6
        w = World(rng, athletes=rng.randint(1, 4), exercises=rng.randint(3, 8), workouts=(0, 4), days=(0, 120),
                  sets=(1, 3), follow=0.3, hidden=0.2)
        me = rng.choice(w.handles)
        count = rng.randint(60, 120) if big else rng.randint(3, 30)
        _mine(w, me, count, (0, 120), rng.sample(TITLES, rng.randint(1, 4)))
        pw = w.pw[me] + ("x" if rng.random() < 0.04 else "")
        lines = [f"login {me} {pw}"]
        for _ in range(rng.randint(1, 10)):
            r = rng.random()
            if r < 0.4:
                a = rng.randint(0, 120)
                b = a + rng.randint(0, 30)
                step = rng.choice([-1, 1]) * rng.choice([1, 2, 3, 7, rng.randint(1, 40)])
                r = rng.random()
                if r < 0.07:
                    a, b = b + 1, a
                elif r < 0.12:
                    b = rng.choice([100000, 100001])
                elif r < 0.17:
                    step = rng.choice([-200, 99950])
                lines.append(f"shift {a} {b} {step}")
            elif r < 0.75:
                key = f"w-{rng.randint(1, count + 2)}" if rng.random() < 0.95 else rng.choice(["w/1", "x" * 33])
                k = rng.choice([0, 1, 2, 3, 8, 8, 9, rng.randint(0, 8)])
                lines.append(" ".join(["tags", key, *[rng.choice(TAGS) for _ in range(k)]]))
            else:
                old, new = rng.sample(TAGS + ["zz"], 2)
                lines.append(f"retag {old} {new}")
        cases.append(_case(_lines(lines), w.text()))
    return cases
