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



class Script:
    """Runs the club commands of one input as whoever logged in last."""

    def __init__(self, lib, c):
        self.lib, self.c = lib, c
        self.tok, self.me, self.ids = None, 0, {}

    def login(self, handle, password):
        try:
            self.tok = self.c.ll_login(handle, password)
        except (self.lib.Denied, self.lib.Invalid):
            self.tok = None
            return [f"{handle}: login denied"]
        self.me = self.c.ll_whoami(self.tok)
        return []

    def athlete(self, handle):
        """The athlete's id, or 0 if no athlete has the handle."""
        if handle not in self.ids:
            try:
                self.ids[handle] = self.c.ll_athlete_find(self.tok, handle).id
            except (self.lib.NotFound, self.lib.Invalid):
                self.ids[handle] = 0
        return self.ids[handle]

    def run(self, cmd, name, args):
        if self.tok is None:
            return [f"{name}: no session"]
        lib, c, tok = self.lib, self.c, self.tok
        try:
            club = c.ll_club_find(tok, name)
        except (lib.NotFound, lib.Invalid):
            return [f"{name}: no such club"]
        if cmd == "join":
            try:
                c.ll_club_join(tok, club.id)
                return [f"{name}: joined"]
            except lib.Denied:
                return [f"{name}: not invited"]
            except lib.Conflict:
                return [f"{name}: already a member"]
        if cmd == "leave":
            try:
                c.ll_club_leave(tok, club.id)
                return [f"{name}: left"]
            except lib.NotFound:
                return [f"{name}: not a member"]
            except lib.Conflict:
                return [f"{name}: owner cannot leave"]
        if cmd == "invite":
            return self.invite(club, name, args)
        if cmd == "staff":
            return self.staff(club, name, args)
        who = args[0]
        a = self.athlete(who)
        if not a:
            return [f"{name}: {who} unknown"]
        if cmd == "kick":
            try:
                c.ll_club_kick(tok, club.id, a)
                return [f"{name}: removed {who}"]
            except lib.NotFound:
                return [f"{name}: {who} not a member"]
            except lib.Denied:
                return [f"{name}: may not remove {who}"]
            except lib.Conflict:
                return [f"{name}: {who} is the owner"]
        try:
            c.ll_club_transfer(tok, club.id, a)
            return [f"{name}: handed to {who}"]
        except lib.NotFound:
            return [f"{name}: {who} not a member"]
        except lib.Denied:
            return [f"{name}: not the owner"]
        except lib.Conflict:
            return [f"{name}: already yours"]

    def invite(self, club, name, handles):
        lib, c, tok = self.lib, self.c, self.tok
        try:
            role = c.ll_club_role(tok, club.id, self.me)
        except lib.NotFound:
            role = ""
        if role not in ("owner", "admin"):
            return [f"{name}: not an admin"]
        out = []
        for who in handles:
            a = self.athlete(who)
            if not a:
                out.append(f"{name}: {who} unknown")
                continue
            try:
                c.ll_club_invite(tok, club.id, a)
                out.append(f"{name}: invited {who}")
            except lib.Conflict:
                out.append(f"{name}: {who} already in")
        return out

    def staff(self, club, name, handles):
        lib, c, tok = self.lib, self.c, self.tok
        if club.owner != self.me:
            return [f"{name}: not the owner"]
        roles, cursor = {}, ""
        while True:
            page, cursor = c.ll_club_members(tok, club.id, cursor, 50)
            roles.update((m.athlete, m.role) for m in page)
            if not cursor:
                break
        out, wanted = [], set()
        for who in handles:
            a = self.athlete(who)
            if not a:
                out.append(f"{name}: {who} unknown")
            elif a == self.me:
                out.append(f"{name}: {who} is the owner")
            elif a not in roles:
                out.append(f"{name}: {who} not a member")
            else:
                wanted.add(a)
                if roles[a] == "member":
                    c.ll_club_set_role(tok, club.id, a, "admin")
                    roles[a] = "admin"
                    out.append(f"{name}: promoted {who}")
        drop = sorted(a for a, r in roles.items() if r == "admin" and a not in wanted)
        names = {}
        for i in range(0, len(drop), 50):
            names.update((x.id, x.handle) for x in c.ll_athletes_get_many(tok, drop[i:i + 50]))
        for a in sorted(drop, key=lambda a: names[a]):
            c.ll_club_set_role(tok, club.id, a, "member")
            roles[a] = "member"
            out.append(f"{name}: demoted {names[a]}")
        admins = sum(1 for r in roles.values() if r == "admin")
        out.append(f"{name}: {admins} admins")
        return out


def solve(case):
    lib = oracle("liftlog", case["fixtures"]["liftlog"])
    c = lib.connect()
    s = Script(lib, c)
    out = []
    for line in case["stdin"].splitlines():
        f = line.split()
        if f[0] == "login":
            out += s.login(f[1], f[2])
        else:
            out += s.run(f[0], f[1], f[2:])
    return {"stdout": _lines(out), "state": {"liftlog": c._dump()}, "calls": {"liftlog": c._calls}}


def _case(stdin, fixture):
    return {"stdin": stdin, "fixtures": {"liftlog": fixture}}


def _invites(w, share):
    """Leaves some invitations pending, sent by each club's owner."""
    c = w.c
    for k in w.clubs.values():
        owner = c._clubs[k].owner
        tok = w.tok[next(h for h in w.handles if w.ids[h] == owner)]
        for h in w.handles:
            if w.rng.random() < share and (k, w.ids[h]) not in c._members:
                c.ll_club_invite(tok, k, w.ids[h])


def _script(rng, w, n):
    """A script that mostly acts where it may, so that most commands change something."""
    c = w.c
    clubs = sorted(w.clubs)
    others = ["ghost", "Ann", "x" * 25]
    lines, me = [], None

    def members(k):
        return [h for h in w.handles if (w.clubs[k], w.ids[h]) in c._members]

    def staff_of(k):
        return [h for h in members(k) if c._members[(w.clubs[k], w.ids[h])].role != "member"]

    for i in range(n):
        if i == 0 or rng.random() < 0.15:
            k = rng.choice(clubs)
            me = rng.choice(staff_of(k)) if rng.random() < 0.7 else rng.choice(w.handles)
            pw = w.pw[me] + ("x" if rng.random() < 0.05 else "")
            lines.append(f"login {me} {pw}")
            continue
        mine = [k for k in clubs if me in staff_of(k)]
        k = rng.choice(mine) if mine and rng.random() < 0.7 else rng.choice(clubs)
        club = rng.choice(["racks", "Iron", "x" * 25]) if rng.random() < 0.05 else k

        def who():
            r = rng.random()
            if r < 0.6 and members(k):
                return rng.choice(members(k))
            return rng.choice(w.handles) if r < 0.95 else rng.choice(others)
        cmd = rng.choice(["join", "join", "leave", "invite", "invite", "staff", "staff", "kick", "kick", "give"])
        if cmd == "join":
            k = rng.choice(clubs)
            lines.append(f"join {k if club == k else club}")
        elif cmd == "leave":
            lines.append(f"leave {club}")
        elif cmd in ("invite", "staff"):
            hs = list(dict.fromkeys(who() for _ in range(rng.randint(0 if cmd == "staff" else 1, 4))))
            lines.append(" ".join([cmd, club, *hs]))
        else:
            lines.append(f"{cmd} {club} {who()}")
    if all(x.startswith("login ") for x in lines):
        lines.append(f"join {rng.choice(clubs)}")
    return lines


def _default():
    names = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal"]
    w = World(random.Random("c53-ll-staff"), names=names, exercises=4, workouts=(0, 2), days=(0, 30), sets=(1, 3),
              follow=0.2, hidden=0.0, today=40)
    w.c._today = 12
    k = w.c.ll_club_create(w.tok["ann"], "iron", False)
    for h, day in (("bo", 15), ("cy", 18), ("dee", 21), ("eve", 30)):
        w.c._today = day
        w.c.ll_club_invite(w.tok["ann"], k, w.ids[h])
        w.c.ll_club_join(w.tok[h], k)
    w.c.ll_club_set_role(w.tok["ann"], k, w.ids["bo"], "admin")
    w.c.ll_club_invite(w.tok["bo"], k, w.ids["gus"])
    w.c._today = 25
    k = w.c.ll_club_create(w.tok["fay"], "chalk", True)
    for h in ("ann", "hal", "gus"):
        w.c.ll_club_join(w.tok[h], k)
    w.c.ll_club_set_role(w.tok["fay"], k, w.ids["hal"], "admin")
    w.c._today = w.today
    w.clubs = {"iron": w.c.ll_club_find(w.tok["ann"], "iron").id, "chalk": k}
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def public():
    pw = DEFAULT.pw
    return [
        _case(_lines([f"login ann {pw['ann']}", "staff iron cy dee gus", "invite iron gus hal zed", "kick iron eve",
                      "staff iron", f"login gus {pw['gus']}", "join iron", "join iron", "leave chalk",
                      "give iron ann"]), FIXTURE),
        _case(_lines([f"login bo {pw['bo']}", "invite iron fay", "kick iron cy", "kick iron ann", "staff iron bo",
                      f"login cy {pw['bo']}", "join chalk", f"login hal {pw['hal']}", "invite chalk eve eve",
                      "kick chalk ann", "kick chalk fay", "join racks"]), FIXTURE),
        _case(_lines([f"login fay {pw['fay']}", "give chalk gus", "staff chalk hal", "give chalk fay",
                      f"login gus {pw['gus']}", "staff chalk ann fay Hal", "leave chalk", "give chalk fay",
                      "leave chalk"]), FIXTURE),
        _case(_lines([f"login eve {pw['eve']}", "leave iron", "join iron", "join chalk", "invite chalk ann",
                      "kick chalk hal", "staff chalk"]), FIXTURE),
        _case(_lines([f"login dee {pw['ann']}", "join chalk", f"login dee {pw['dee']}", "join chalk"]), FIXTURE),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        big = n >= 42
        w = World(rng, athletes=rng.randint(55, 70) if big else rng.randint(3, 12), exercises=3, workouts=(0, 1),
                  days=(0, 30), sets=(1, 2), clubs=rng.randint(1, 4), club_size=(50, 60) if big else (1, 8),
                  follow=0.1, hidden=0.2)
        _invites(w, 0.05 if big else 0.2)
        cases.append(_case(_lines(_script(rng, w, rng.randint(8, 40))), w.text()))
    return cases
