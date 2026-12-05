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


def _pages(fn):
    items, cursor = [], ""
    while True:
        page, cursor = fn(cursor)
        items += page
        if not cursor:
            return items


def _cheer(lib, c, tok, me, cheered, name, day):
    try:
        club = c.ll_club_find(tok, name)
    except (lib.NotFound, lib.Invalid):
        return [f"{name}: no such club"]
    others, handles, member, cursor = [], {}, False, ""
    while True:
        page, cursor = c.ll_club_members(tok, club.id, cursor, 50)
        ids = [m.athlete for m in page if m.athlete != me]
        member = member or len(ids) < len(page)
        others += ids
        if ids:
            handles.update((a.id, a.handle) for a in c.ll_athletes_get_many(tok, ids))
        if not cursor:
            break
    if not member:
        return [f"{name}: not a member"]
    out, todo = [], []
    for a in sorted(others):
        try:
            records = _pages(lambda cur: c.ll_records_since(tok, a, day, cur, 50))
        except lib.Denied:
            todo.append((a, None))
            continue
        todo.append((a, [r for r in records if r.id not in cheered]))
    names = {}
    for ids in _chunks(sorted({r.exercise for _, rs in todo if rs for r in rs}), 50):
        names.update((e.id, e.name) for e in c.ll_exercises_get_many(tok, ids))
    posted = 0
    for a, records in todo:
        if records is None:
            out.append(f"{handles[a]} private")
            continue
        for r in records:
            c.ll_comment_post(tok, "record", r.id, f"Nice {names[r.exercise]}: {kg(r.grams)} kg x {r.reps}")
            cheered.add(r.id)
            posted += 1
            out.append(f"{handles[a]} {names[r.exercise]} {kg(r.grams)} x {r.reps}")
    out.append(f"{name}: {posted} new")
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
    me = c.ll_whoami(tok)
    mine = _pages(lambda cur: c.ll_comments_by(tok, me, cur, 50))
    cheered = {k.target for k in mine if k.kind == "record"}
    out = []
    for line in lines[1:]:
        _, name, day = line.split()
        out += _cheer(lib, c, tok, me, cheered, name, int(day))
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


def _comments(w, me, share):
    """Gives me comments on about share of the records I can see, and others
    some comments of their own, so that only mine say what is cheered."""
    c, rng = w.c, w.rng
    for r in sorted(c._records.values(), key=lambda r: r.id):
        if rng.random() < share:
            try:
                c.ll_comment_post(w.tok[me], "record", r.id, rng.choice(["Nice", "Strong!", "PR :)"]))
            except w.lib.Denied:
                pass
        if rng.random() < 0.2:
            other = rng.choice(w.handles)
            try:
                c.ll_comment_post(w.tok[other], "record", r.id, "Well done")
            except w.lib.Denied:
                pass
    for wid in rng.sample(sorted(c._workouts), min(5, len(c._workouts))):
        try:
            c.ll_comment_post(w.tok[me], "workout", wid, "Good session")
        except w.lib.Denied:
            pass


def _default():
    names = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal"]
    w = World(random.Random("c49-ll-cheer"), names=names, exercises=6, workouts=(1, 4), days=(0, 40), sets=(1, 4),
              follow=0.25, hidden=0.0, today=42)
    w.club("iron", ["ann", "bo", "cy", "dee", "eve"])
    w.club("chalk", ["fay", "gus", "hal", "ann"])
    w.club("grip", ["hal", "gus"])
    w.c.ll_athlete_set_hidden(w.tok["cy"], True)
    if w.c.ll_follows(w.tok["cy"], w.ids["cy"], w.ids["ann"]):
        w.c.ll_unfollow(w.tok["cy"], w.ids["ann"])
    _comments(w, "ann", 0.3)
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "cheer iron 30", "cheer grip 0", "cheer racks 0"]), FIXTURE),
        _case(_lines([f"login ann {pw['ann']}", "cheer chalk 35", "cheer chalk 0", "cheer iron 0"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "cheer iron 100000", "cheer Iron 0", "cheer iron 20"]), FIXTURE),
        _case(_lines([f"login hal {pw['hal']}", "cheer grip 0", "cheer chalk 10", "cheer grip 0"]), FIXTURE),
        _case(_lines([f"login ann {pw['bo']}", "cheer iron 0"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        big = n >= 30
        w = World(rng, athletes=rng.randint(40, 70) if big else rng.randint(3, 14), exercises=rng.randint(3, 14),
                  workouts=(0, 5), days=(0, 120), sets=(1, 5), follow=0.1 if big else 0.3, hidden=0.25)
        me = rng.choice(w.handles)
        names = sorted(rng.sample(CLUBS, rng.randint(1, 4)))
        for name in names:
            size = rng.randint(20, len(w.handles)) if big else rng.randint(1, len(w.handles))
            members = rng.sample(w.handles, size)
            if me not in members and rng.random() < 0.8:
                members.append(me)
            w.club(name, members)
        _comments(w, me, rng.choice([0.0, 0.3, 0.6, 0.9]))
        pw = w.pw[me] + ("x" if rng.random() < 0.04 else "")
        lines = [f"login {me} {pw}"]
        for _ in range(rng.randint(1, 5)):
            name = rng.choice(names) if rng.random() < 0.85 else rng.choice(CLUBS + ["Iron", "x" * 25])
            lines.append(f"cheer {name} {rng.choice([0, rng.randint(0, 130), rng.randint(60, 125), 100000])}")
        cases.append(_case(_lines(lines), w.text()))
    return cases
