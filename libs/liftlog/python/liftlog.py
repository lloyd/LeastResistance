"""liftlog: a workout-logging site. See liftlog.md."""
import re
from collections import namedtuple

_FIXTURE = "liftlog_fixture.txt"
_STATE = "liftlog_state.txt"
_SLUG = re.compile(r"[a-z0-9_]{1,24}")
_WORD = re.compile(r"[A-Za-z0-9_.:-]{1,32}")
_CURSOR = re.compile(r"c[1-9][0-9]{0,8}")
_MAX_DAY = 100000
_MAX_GRAMS = 1000000
_MAX_REPS = 1000
_MAX_WAIT = 10000
_PAGE_MAX = 50
_BATCH_MAX = 50
_SET_BATCH_MAX = 20
_SETS_MAX = 50
_TAGS_MAX = 8
_TEXT_MAX = 140
_KINDS = ("workout", "record", "club")


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class Denied(Error):
    kind = "denied"


class Unauthorized(Error):
    kind = "unauthorized"


class Expired(Error):
    kind = "expired"


class RateLimited(Error):
    kind = "rate_limited"


class Retryable(Error):
    kind = "retryable"


class Failed(Error):
    kind = "failed"


Athlete = namedtuple("Athlete", "id handle name hidden")
Stats = namedtuple("Stats", "workouts sets volume records")
Exercise = namedtuple("Exercise", "id name group")
Workout = namedtuple("Workout", "id athlete day title key sets")
Set = namedtuple("Set", "id workout exercise grams reps")
Record = namedtuple("Record", "id athlete exercise grams reps day workout")
Club = namedtuple("Club", "id name owner open members")
Member = namedtuple("Member", "athlete role since")
Comment = namedtuple("Comment", "id author kind target day text")
Upload = namedtuple("Upload", "id day title key state workout lines")


class _Row:
    def __init__(self, **kw):
        self.__dict__.update(kw)


def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _slug(s):
    if not isinstance(s, str) or not _SLUG.fullmatch(s):
        raise Invalid(f"bad name {s!r}")


def _word(s):
    if not isinstance(s, str) or not _WORD.fullmatch(s):
        raise Invalid(f"bad word {s!r}")


def _text(s):
    ok = isinstance(s, str) and 1 <= len(s) <= _TEXT_MAX and all(" " <= ch <= "~" for ch in s)
    if not ok or s[0] == " " or s[-1] == " ":
        raise Invalid("bad text")


def _range(v, lo, hi, what):
    if not _is_int(v) or not lo <= v <= hi:
        raise Invalid(f"bad {what} {v!r}")


def _day(d):
    _range(d, 0, _MAX_DAY, "day")


def _load(grams, reps):
    _range(grams, 0, _MAX_GRAMS, "grams")
    _range(reps, 1, _MAX_REPS, "reps")


def _kind(kind):
    if kind not in _KINDS:
        raise Invalid(f"bad kind {kind!r}")


def _cursor(cursor, limit):
    """The offset a cursor stands for, after checking it and the page size."""
    _range(limit, 1, _PAGE_MAX, "limit")
    if cursor == "":
        return 0
    if not isinstance(cursor, str) or not _CURSOR.fullmatch(cursor):
        raise Invalid(f"bad cursor {cursor!r}")
    return int(cursor[1:])


def _slice(items, off, limit):
    end = off + limit
    return items[off:end], (f"c{end}" if end < len(items) else "")


def _ids(ids, cap):
    if not isinstance(ids, list) or not 1 <= len(ids) <= cap or not all(_is_int(i) for i in ids):
        raise Invalid("bad id list")
    return sorted(set(ids))


def _parse(text):
    db = {"athlete": {}, "exercise": {}, "workout": {}, "set": {}, "record": {}, "club": {},
          "comment": {}, "upload": {}, "tags": set(), "members": {}, "invites": set(), "follows": set(),
          "today": 0, "limit": None, "ttl": 0, "faults": {}, "ids": 0}
    for line in text.split("\n"):
        f = line.split(" ")
        op, n = f[0], [int(x) if x.lstrip("-").isdigit() else 0 for x in f[1:]]
        if op == "athlete" and len(f) >= 6:
            db["athlete"][n[0]] = _Row(id=n[0], handle=f[2], password=f[3], name=f[4], hidden=n[4] != 0)
        elif op == "exercise" and len(f) >= 4:
            db["exercise"][n[0]] = _Row(id=n[0], name=f[2], group=f[3])
        elif op == "workout" and len(f) >= 6:
            db["workout"][n[0]] = _Row(id=n[0], athlete=n[1], day=n[2], title=f[4], key="" if f[5] == "-" else f[5])
        elif op == "set" and len(f) >= 6:
            db["set"][n[0]] = _Row(id=n[0], workout=n[1], exercise=n[2], grams=n[3], reps=n[4])
        elif op == "tag" and len(f) >= 3:
            db["tags"].add((n[0], f[2]))
        elif op == "record" and len(f) >= 8:
            db["record"][n[0]] = _Row(id=n[0], athlete=n[1], exercise=n[2], grams=n[3], reps=n[4], day=n[5],
                                      workout=n[6])
        elif op == "club" and len(f) >= 5:
            db["club"][n[0]] = _Row(id=n[0], name=f[2], owner=n[2], open=n[3] != 0)
        elif op == "member" and len(f) >= 5:
            db["members"][(n[0], n[1])] = _Row(role=f[3], since=n[3])
        elif op == "invite" and len(f) >= 3:
            db["invites"].add((n[0], n[1]))
        elif op == "follow" and len(f) >= 3:
            db["follows"].add((n[0], n[1]))
        elif op == "comment" and len(f) >= 7:
            db["comment"][n[0]] = _Row(id=n[0], author=n[1], kind=f[3], target=n[3], day=n[4],
                                       text=line.split(" ", 6)[6])
        elif op == "upload" and len(f) >= 8:
            db["upload"][n[0]] = _Row(id=n[0], athlete=n[1], day=n[2], title=f[4], key="" if f[5] == "-" else f[5],
                                      state=f[6], workout=n[6], lines=[])
        elif op == "line" and len(f) >= 5 and n[0] in db["upload"]:
            db["upload"][n[0]].lines.append((n[1], n[2], n[3]))
        elif op == "today" and len(f) >= 2:
            db["today"] = n[0]
        elif op == "limit" and len(f) >= 3 and n[0] > 0 and n[1] > 0:
            db["limit"] = (n[0], n[1])
        elif op == "ttl" and len(f) >= 2:
            db["ttl"] = n[0]
        elif op == "fault" and len(f) >= 4:
            db["faults"][(f[1], n[1])] = f[3]
        elif op == "ids" and len(f) >= 2:
            db["ids"] = n[0]
    return db


class Client:
    def __init__(self, fixture, save):
        db = _parse(fixture)
        self._athletes, self._exercises = db["athlete"], db["exercise"]
        self._workouts, self._sets, self._records = db["workout"], db["set"], db["record"]
        self._clubs, self._comments, self._uploads = db["club"], db["comment"], db["upload"]
        self._tags, self._members, self._invites, self._follows = db["tags"], db["members"], db["invites"], db["follows"]
        self._today, self._limit, self._ttl, self._faults = db["today"], db["limit"], db["ttl"], db["faults"]
        top = 0
        for table in (self._athletes, self._exercises, self._workouts, self._sets, self._records, self._clubs,
                      self._comments, self._uploads):
            top = max([top, *table])
        self._next_id = max(db["ids"], top + 1)
        self._sessions, self._logins = {}, 0
        self._clock, self._window, self._used = 0, -1, 0
        self._tally = {}
        self._save_to = save
        self._calls = 0

    def _dump(self):
        out = []
        for a in sorted(self._athletes.values(), key=lambda r: r.id):
            out.append(f"athlete {a.id} {a.handle} {a.password} {a.name} {int(a.hidden)}")
        for e in sorted(self._exercises.values(), key=lambda r: r.id):
            out.append(f"exercise {e.id} {e.name} {e.group}")
        for w in sorted(self._workouts.values(), key=lambda r: r.id):
            out.append(f"workout {w.id} {w.athlete} {w.day} {w.title} {w.key or '-'}")
        for s in sorted(self._sets.values(), key=lambda r: r.id):
            out.append(f"set {s.id} {s.workout} {s.exercise} {s.grams} {s.reps}")
        for w, t in sorted(self._tags):
            out.append(f"tag {w} {t}")
        for r in sorted(self._records.values(), key=lambda r: r.id):
            out.append(f"record {r.id} {r.athlete} {r.exercise} {r.grams} {r.reps} {r.day} {r.workout}")
        for c in sorted(self._clubs.values(), key=lambda r: r.id):
            out.append(f"club {c.id} {c.name} {c.owner} {int(c.open)}")
        for (c, a), m in sorted(self._members.items()):
            out.append(f"member {c} {a} {m.role} {m.since}")
        for c, a in sorted(self._invites):
            out.append(f"invite {c} {a}")
        for a, b in sorted(self._follows):
            out.append(f"follow {a} {b}")
        for c in sorted(self._comments.values(), key=lambda r: r.id):
            out.append(f"comment {c.id} {c.author} {c.kind} {c.target} {c.day} {c.text}")
        for u in sorted(self._uploads.values(), key=lambda r: r.id):
            out.append(f"upload {u.id} {u.athlete} {u.day} {u.title} {u.key or '-'} {u.state} {u.workout}")
            out.extend(f"line {u.id} {e} {g} {r}" for e, g, r in u.lines)
        return "".join(line + "\n" for line in out)

    def _done(self):
        if self._save_to:
            with open(self._save_to, "w") as f:
                f.write(self._dump() + f"calls {self._calls}\n")

    def _open_call(self, fn):
        self._calls += 1
        self._clock += 1
        try:
            return fn()
        finally:
            self._done()

    def _call(self, token, metered, fn):
        """Counts the call, ticks the clock, checks the session and, for a
        metered function, the rate limit, then runs fn with the athlete id."""
        self._calls += 1
        self._clock += 1
        try:
            me = self._session(token)
            if metered:
                self._meter()
            return fn(me)
        finally:
            self._done()

    def _session(self, token):
        s = self._sessions.get(token) if isinstance(token, str) else None
        if s is None:
            raise Unauthorized("no such session")
        if self._ttl and s[1] >= self._ttl:
            del self._sessions[token]
            raise Expired("session expired")
        s[1] += 1
        return s[0]

    def _meter(self):
        if self._limit is None:
            return
        most, per = self._limit
        w = (self._clock - 1) // per
        if w != self._window:
            self._window, self._used = w, 0
        if self._used >= most:
            raise RateLimited("rate limited")
        self._used += 1

    def _fault(self, op):
        n = self._tally.get(op, 0) + 1
        self._tally[op] = n
        return self._faults.get((op, n), "")

    def _new_id(self):
        self._next_id += 1
        return self._next_id - 1

    def _get(self, table, key, what):
        row = table.get(key) if _is_int(key) else None
        if row is None:
            raise NotFound(f"no {what} {key!r}")
        return row

    def _athlete(self, a):
        return self._get(self._athletes, a, "athlete")

    def _workout(self, w):
        return self._get(self._workouts, w, "workout")

    def _club(self, c):
        return self._get(self._clubs, c, "club")

    def _can_see(self, me, athlete):
        return athlete == me or not self._athletes[athlete].hidden or (athlete, me) in self._follows

    def _see(self, me, athlete):
        if not self._can_see(me, athlete):
            raise Denied("hidden athlete")

    def _own(self, me, athlete):
        if athlete != me:
            raise Denied("not yours")

    def _role(self, club, athlete):
        m = self._members.get((club, athlete))
        return m.role if m else ""

    def _target(self, kind, target):
        """The athlete whose visibility guards a comment target, or 0 for a club."""
        if kind == "workout":
            return self._workout(target).athlete
        if kind == "record":
            return self._get(self._records, target, "record").athlete
        self._club(target)
        return 0

    def _sets_of(self, w):
        return sorted((s for s in self._sets.values() if s.workout == w), key=lambda s: s.id)

    def _athlete_view(self, a):
        return Athlete(a.id, a.handle, a.name, a.hidden)

    def _workout_view(self, w):
        return Workout(w.id, w.athlete, w.day, w.title, w.key, sum(1 for s in self._sets.values() if s.workout == w.id))

    def _workout_views(self, rows):
        counts = {}
        for s in self._sets.values():
            counts[s.workout] = counts.get(s.workout, 0) + 1
        return [Workout(w.id, w.athlete, w.day, w.title, w.key, counts.get(w.id, 0)) for w in rows]

    @staticmethod
    def _set_view(s):
        return Set(s.id, s.workout, s.exercise, s.grams, s.reps)

    @staticmethod
    def _record_view(r):
        return Record(r.id, r.athlete, r.exercise, r.grams, r.reps, r.day, r.workout)

    def _club_view(self, c):
        return Club(c.id, c.name, c.owner, c.open, sum(1 for (k, _) in self._members if k == c.id))

    @staticmethod
    def _comment_view(c):
        return Comment(c.id, c.author, c.kind, c.target, c.day, c.text)

    @staticmethod
    def _upload_view(u):
        return Upload(u.id, u.day, u.title, u.key, u.state, u.workout, len(u.lines))

    def _bump(self, athlete, exercise, grams, reps, day, workout):
        """Raises the athlete's record for the exercise if the set beats it."""
        for r in self._records.values():
            if r.athlete == athlete and r.exercise == exercise:
                if grams > r.grams or (grams == r.grams and reps > r.reps):
                    r.grams, r.reps, r.day, r.workout = grams, reps, day, workout
                return
        rid = self._new_id()
        self._records[rid] = _Row(id=rid, athlete=athlete, exercise=exercise, grams=grams, reps=reps, day=day,
                                  workout=workout)

    def _add_set(self, w, exercise, grams, reps):
        sid = self._new_id()
        self._sets[sid] = _Row(id=sid, workout=w.id, exercise=exercise, grams=grams, reps=reps)
        self._bump(w.athlete, exercise, grams, reps, w.day, w.id)
        return sid

    def _make_workout(self, athlete, day, title, key):
        wid = self._new_id()
        w = _Row(id=wid, athlete=athlete, day=day, title=title, key=key)
        self._workouts[wid] = w
        return w

    # Sessions and the site.

    def @@ll_register(self, «handle, password, name»):
        def go():
            _slug(handle)
            _word(password)
            _word(name)
            if any(a.handle == handle for a in self._athletes.values()):
                raise Conflict(f"handle {handle} taken")
            aid = self._new_id()
            self._athletes[aid] = _Row(id=aid, handle=handle, password=password, name=name, hidden=False)
            return aid
        return self._open_call(go)

    def @@ll_login(self, «handle, password»):
        def go():
            _slug(handle)
            _word(password)
            a = next((a for a in self._athletes.values() if a.handle == handle), None)
            if a is None or a.password != password:
                raise Denied("bad credentials")
            self._logins += 1
            token = f"tok{self._logins}"
            self._sessions[token] = [a.id, 0]
            return token
        return self._open_call(go)

    def @@ll_logout(self, «token»):
        def go(me):
            del self._sessions[token]
        return self._call(token, False, go)

    def @@ll_whoami(self, «token»):
        return self._call(token, True, lambda me: me)

    def @@ll_today(self, «token»):
        return self._call(token, True, lambda me: self._today)

    def @@ll_quota(self, «token»):
        def go(me):
            if self._limit is None:
                return -1
            most, per = self._limit
            if (self._clock - 1) // per != self._window:
                return most
            return most - self._used
        return self._call(token, False, go)

    def @@ll_retry_after(self, «token»):
        def go(me):
            if self._limit is None:
                return 0
            most, per = self._limit
            w = (self._clock - 1) // per
            if w != self._window or self._used < most:
                return 0
            return (w + 1) * per - self._clock
        return self._call(token, False, go)

    def @@ll_wait(self, «token, ticks»):
        def go(me):
            _range(ticks, 1, _MAX_WAIT, "ticks")
            self._clock += ticks - 1
        return self._call(token, False, go)

    # Athletes.

    def @@ll_athlete_get(self, «token, athlete»):
        return self._call(token, True, lambda me: self._athlete_view(self._athlete(athlete)))

    def @@ll_athlete_find(self, «token, handle»):
        def go(me):
            _slug(handle)
            a = next((a for a in self._athletes.values() if a.handle == handle), None)
            if a is None:
                raise NotFound(f"no athlete {handle}")
            return self._athlete_view(a)
        return self._call(token, True, go)

    def @@ll_athletes_get_many(self, «token, ids»):
        def go(me):
            want = _ids(ids, _BATCH_MAX)
            return [self._athlete_view(self._athlete(a)) for a in want]
        return self._call(token, True, go)

    def @@ll_athletes_list(self, «token, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            rows = sorted(self._athletes.values(), key=lambda a: a.id)
            return _slice([self._athlete_view(a) for a in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_athletes_search(self, «token, prefix, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            if prefix != "":
                _slug(prefix)
            rows = sorted((a for a in self._athletes.values() if a.handle.startswith(prefix)), key=lambda a: a.handle)
            return _slice([self._athlete_view(a) for a in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_athlete_rename(self, «token, name»):
        def go(me):
            _word(name)
            self._athletes[me].name = name
        return self._call(token, True, go)

    def @@ll_athlete_set_hidden(self, «token, hidden»):
        def go(me):
            if not isinstance(hidden, bool):
                raise Invalid("bad flag")
            self._athletes[me].hidden = hidden
        return self._call(token, True, go)

    def @@ll_athlete_stats(self, «token, athlete»):
        def go(me):
            self._athlete(athlete)
            self._see(me, athlete)
            ws = {w.id for w in self._workouts.values() if w.athlete == athlete}
            sets = [s for s in self._sets.values() if s.workout in ws]
            records = sum(1 for r in self._records.values() if r.athlete == athlete)
            return Stats(len(ws), len(sets), sum(s.grams * s.reps for s in sets), records)
        return self._call(token, True, go)

    # Exercises.

    def @@ll_exercise_get(self, «token, exercise»):
        def go(me):
            e = self._get(self._exercises, exercise, "exercise")
            return Exercise(e.id, e.name, e.group)
        return self._call(token, True, go)

    def @@ll_exercise_find(self, «token, name»):
        def go(me):
            _slug(name)
            e = next((e for e in self._exercises.values() if e.name == name), None)
            if e is None:
                raise NotFound(f"no exercise {name}")
            return Exercise(e.id, e.name, e.group)
        return self._call(token, True, go)

    def @@ll_exercises_get_many(self, «token, ids»):
        def go(me):
            want = _ids(ids, _BATCH_MAX)
            rows = [self._get(self._exercises, e, "exercise") for e in want]
            return [Exercise(e.id, e.name, e.group) for e in rows]
        return self._call(token, True, go)

    def @@ll_exercises_list(self, «token, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            rows = sorted(self._exercises.values(), key=lambda e: e.id)
            return _slice([Exercise(e.id, e.name, e.group) for e in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_exercises_in_group(self, «token, group, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            _slug(group)
            rows = sorted((e for e in self._exercises.values() if e.group == group), key=lambda e: e.name)
            return _slice([Exercise(e.id, e.name, e.group) for e in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_exercise_create(self, «token, name, group»):
        def go(me):
            _slug(name)
            _slug(group)
            if any(e.name == name for e in self._exercises.values()):
                raise Conflict(f"exercise {name} exists")
            eid = self._new_id()
            self._exercises[eid] = _Row(id=eid, name=name, group=group)
            return eid
        return self._call(token, True, go)

    # Workouts.

    def @@ll_workout_create(self, «token, day, title»):
        def go(me):
            _day(day)
            _word(title)
            return self._make_workout(me, day, title, "").id
        return self._call(token, True, go)

    def @@ll_workout_get(self, «token, workout»):
        def go(me):
            w = self._workout(workout)
            self._see(me, w.athlete)
            return self._workout_view(w)
        return self._call(token, True, go)

    def @@ll_workout_find(self, «token, athlete, key»):
        def go(me):
            _word(key)
            self._athlete(athlete)
            self._see(me, athlete)
            w = next((w for w in self._workouts.values() if w.athlete == athlete and w.key == key), None)
            if w is None:
                raise NotFound(f"no workout with key {key}")
            return self._workout_view(w)
        return self._call(token, True, go)

    def @@ll_workouts_get_many(self, «token, ids»):
        def go(me):
            want = _ids(ids, _BATCH_MAX)
            rows = [self._workout(w) for w in want]
            for w in rows:
                self._see(me, w.athlete)
            return self._workout_views(rows)
        return self._call(token, True, go)

    def @@ll_workouts_list(self, «token, athlete, first, last, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            _day(first)
            _day(last)
            if first > last:
                raise Invalid("first day after last")
            self._athlete(athlete)
            self._see(me, athlete)
            rows = sorted((w for w in self._workouts.values() if w.athlete == athlete and first <= w.day <= last),
                          key=lambda w: (w.day, w.id))
            return _slice(self._workout_views(rows), off, limit)
        return self._call(token, True, go)

    def @@ll_feed(self, «token, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            rows = sorted((w for w in self._workouts.values()
                           if (me, w.athlete) in self._follows and self._can_see(me, w.athlete)),
                          key=lambda w: (-w.day, -w.id))
            return _slice(self._workout_views(rows), off, limit)
        return self._call(token, True, go)

    def @@ll_workout_rename(self, «token, workout, title»):
        def go(me):
            _word(title)
            w = self._workout(workout)
            self._own(me, w.athlete)
            w.title = title
        return self._call(token, True, go)

    def @@ll_workout_move(self, «token, workout, day»):
        def go(me):
            _day(day)
            w = self._workout(workout)
            self._own(me, w.athlete)
            w.day = day
        return self._call(token, True, go)

    def @@ll_workout_delete(self, «token, workout»):
        def go(me):
            w = self._workout(workout)
            self._own(me, w.athlete)
            del self._workouts[w.id]
            for s in self._sets_of(w.id):
                del self._sets[s.id]
            self._tags -= {t for t in self._tags if t[0] == w.id}
            for c in [c for c in self._comments.values() if c.kind == "workout" and c.target == w.id]:
                del self._comments[c.id]
        return self._call(token, True, go)

    def @@ll_workout_copy(self, «token, workout, day»):
        def go(me):
            _day(day)
            src = self._workout(workout)
            self._see(me, src.athlete)
            w = self._make_workout(me, day, src.title, "")
            for s in self._sets_of(src.id):
                self._add_set(w, s.exercise, s.grams, s.reps)
            return w.id
        return self._call(token, True, go)

    def @@ll_workout_tag(self, «token, workout, tag»):
        def go(me):
            _slug(tag)
            w = self._workout(workout)
            self._own(me, w.athlete)
            if (w.id, tag) in self._tags:
                raise Conflict(f"already tagged {tag}")
            if sum(1 for t in self._tags if t[0] == w.id) >= _TAGS_MAX:
                raise Conflict("too many tags")
            self._tags.add((w.id, tag))
        return self._call(token, True, go)

    def @@ll_workout_untag(self, «token, workout, tag»):
        def go(me):
            _slug(tag)
            w = self._workout(workout)
            self._own(me, w.athlete)
            if (w.id, tag) not in self._tags:
                raise NotFound(f"not tagged {tag}")
            self._tags.discard((w.id, tag))
        return self._call(token, True, go)

    def @@ll_workout_tags(self, «token, workout»):
        def go(me):
            w = self._workout(workout)
            self._see(me, w.athlete)
            return sorted(t for k, t in self._tags if k == w.id)
        return self._call(token, True, go)

    def @@ll_workouts_tagged(self, «token, athlete, tag, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            _slug(tag)
            self._athlete(athlete)
            self._see(me, athlete)
            rows = sorted((w for w in self._workouts.values() if w.athlete == athlete and (w.id, tag) in self._tags),
                          key=lambda w: w.id)
            return _slice(self._workout_views(rows), off, limit)
        return self._call(token, True, go)

    # Sets.

    def @@ll_set_add(self, «token, workout, exercise, grams, reps»):
        def go(me):
            _load(grams, reps)
            w = self._workout(workout)
            self._get(self._exercises, exercise, "exercise")
            self._own(me, w.athlete)
            if len(self._sets_of(w.id)) >= _SETS_MAX:
                raise Conflict("workout is full")
            return self._add_set(w, exercise, grams, reps)
        return self._call(token, True, go)

    def @@ll_set_get(self, «token, set»):
        def go(me):
            s = self._get(self._sets, set, "set")
            self._see(me, self._workouts[s.workout].athlete)
            return self._set_view(s)
        return self._call(token, True, go)

    def @@ll_set_update(self, «token, set, grams, reps»):
        def go(me):
            _load(grams, reps)
            s = self._get(self._sets, set, "set")
            w = self._workouts[s.workout]
            self._own(me, w.athlete)
            s.grams, s.reps = grams, reps
            self._bump(w.athlete, s.exercise, grams, reps, w.day, w.id)
        return self._call(token, True, go)

    def @@ll_set_delete(self, «token, set»):
        def go(me):
            s = self._get(self._sets, set, "set")
            self._own(me, self._workouts[s.workout].athlete)
            del self._sets[s.id]
        return self._call(token, True, go)

    def @@ll_sets_list(self, «token, workout, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            w = self._workout(workout)
            self._see(me, w.athlete)
            return _slice([self._set_view(s) for s in self._sets_of(w.id)], off, limit)
        return self._call(token, True, go)

    def @@ll_sets_for_workouts(self, «token, ids»):
        def go(me):
            want = _ids(ids, _SET_BATCH_MAX)
            rows = [self._workout(w) for w in want]
            for w in rows:
                self._see(me, w.athlete)
            return [self._set_view(s) for w in rows for s in self._sets_of(w.id)]
        return self._call(token, True, go)

    def @@ll_sets_by_exercise(self, «token, athlete, exercise, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            self._athlete(athlete)
            self._get(self._exercises, exercise, "exercise")
            self._see(me, athlete)
            rows = sorted((s for s in self._sets.values()
                           if s.exercise == exercise and self._workouts[s.workout].athlete == athlete),
                          key=lambda s: s.id)
            return _slice([self._set_view(s) for s in rows], off, limit)
        return self._call(token, True, go)

    # Personal records.

    def @@ll_record_get(self, «token, record»):
        def go(me):
            r = self._get(self._records, record, "record")
            self._see(me, r.athlete)
            return self._record_view(r)
        return self._call(token, True, go)

    def @@ll_record_find(self, «token, athlete, exercise»):
        def go(me):
            self._athlete(athlete)
            self._get(self._exercises, exercise, "exercise")
            self._see(me, athlete)
            r = next((r for r in self._records.values() if r.athlete == athlete and r.exercise == exercise), None)
            if r is None:
                raise NotFound("no record")
            return self._record_view(r)
        return self._call(token, True, go)

    def @@ll_records_get_many(self, «token, ids»):
        def go(me):
            want = _ids(ids, _BATCH_MAX)
            rows = [self._get(self._records, r, "record") for r in want]
            for r in rows:
                self._see(me, r.athlete)
            return [self._record_view(r) for r in rows]
        return self._call(token, True, go)

    def @@ll_records_list(self, «token, athlete, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            self._athlete(athlete)
            self._see(me, athlete)
            rows = sorted((r for r in self._records.values() if r.athlete == athlete), key=lambda r: r.exercise)
            return _slice([self._record_view(r) for r in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_records_since(self, «token, athlete, day, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            _day(day)
            self._athlete(athlete)
            self._see(me, athlete)
            rows = sorted((r for r in self._records.values() if r.athlete == athlete and r.day >= day),
                          key=lambda r: r.exercise)
            return _slice([self._record_view(r) for r in rows], off, limit)
        return self._call(token, True, go)

    # Clubs.

    def @@ll_club_create(self, «token, name, open»):
        def go(me):
            _slug(name)
            if not isinstance(open, bool):
                raise Invalid("bad flag")
            if any(c.name == name for c in self._clubs.values()):
                raise Conflict(f"club {name} exists")
            cid = self._new_id()
            self._clubs[cid] = _Row(id=cid, name=name, owner=me, open=open)
            self._members[(cid, me)] = _Row(role="owner", since=self._today)
            return cid
        return self._call(token, True, go)

    def @@ll_club_get(self, «token, club»):
        return self._call(token, True, lambda me: self._club_view(self._club(club)))

    def @@ll_club_find(self, «token, name»):
        def go(me):
            _slug(name)
            c = next((c for c in self._clubs.values() if c.name == name), None)
            if c is None:
                raise NotFound(f"no club {name}")
            return self._club_view(c)
        return self._call(token, True, go)

    def @@ll_clubs_list(self, «token, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            rows = sorted(self._clubs.values(), key=lambda c: c.id)
            return _slice([self._club_view(c) for c in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_clubs_of(self, «token, athlete, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            self._athlete(athlete)
            rows = sorted((self._clubs[c] for (c, a) in self._members if a == athlete), key=lambda c: c.id)
            return _slice([self._club_view(c) for c in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_club_join(self, «token, club»):
        def go(me):
            c = self._club(club)
            member = (c.id, me) in self._members
            if not (c.open or member or (c.id, me) in self._invites):
                raise Denied("club is closed")
            if member:
                raise Conflict("already a member")
            self._invites.discard((c.id, me))
            self._members[(c.id, me)] = _Row(role="member", since=self._today)
        return self._call(token, True, go)

    def @@ll_club_leave(self, «token, club»):
        def go(me):
            c = self._club(club)
            role = self._role(c.id, me)
            if not role:
                raise NotFound("not a member")
            if role == "owner":
                raise Conflict("the owner cannot leave")
            del self._members[(c.id, me)]
        return self._call(token, True, go)

    def @@ll_club_members(self, «token, club, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            c = self._club(club)
            rows = sorted((a, m) for (k, a), m in self._members.items() if k == c.id)
            return _slice([Member(a, m.role, m.since) for a, m in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_club_role(self, «token, club, athlete»):
        def go(me):
            c = self._club(club)
            self._athlete(athlete)
            role = self._role(c.id, athlete)
            if not role:
                raise NotFound("not a member")
            return role
        return self._call(token, True, go)

    def @@ll_club_set_role(self, «token, club, athlete, role»):
        def go(me):
            if role not in ("admin", "member"):
                raise Invalid(f"bad role {role!r}")
            c = self._club(club)
            self._athlete(athlete)
            if not self._role(c.id, athlete):
                raise NotFound("not a member")
            if c.owner != me:
                raise Denied("not the owner")
            if athlete == c.owner:
                raise Conflict("the owner keeps its role")
            self._members[(c.id, athlete)].role = role
        return self._call(token, True, go)

    def @@ll_club_kick(self, «token, club, athlete»):
        def go(me):
            c = self._club(club)
            self._athlete(athlete)
            target = self._role(c.id, athlete)
            if not target:
                raise NotFound("not a member")
            mine = self._role(c.id, me)
            if not (mine == "owner" or (mine == "admin" and target == "member")):
                raise Denied("not allowed")
            if target == "owner":
                raise Conflict("the owner cannot be removed")
            del self._members[(c.id, athlete)]
        return self._call(token, True, go)

    def @@ll_club_invite(self, «token, club, athlete»):
        def go(me):
            c = self._club(club)
            self._athlete(athlete)
            if self._role(c.id, me) not in ("owner", "admin"):
                raise Denied("not an admin")
            if self._role(c.id, athlete) or (c.id, athlete) in self._invites:
                raise Conflict("already a member or invited")
            self._invites.add((c.id, athlete))
        return self._call(token, True, go)

    def @@ll_club_invites(self, «token, club, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            c = self._club(club)
            if self._role(c.id, me) not in ("owner", "admin"):
                raise Denied("not an admin")
            return _slice(sorted(a for k, a in self._invites if k == c.id), off, limit)
        return self._call(token, True, go)

    def @@ll_club_rename(self, «token, club, name»):
        def go(me):
            _slug(name)
            c = self._club(club)
            if c.owner != me:
                raise Denied("not the owner")
            if any(k.name == name for k in self._clubs.values()):
                raise Conflict(f"club {name} exists")
            c.name = name
        return self._call(token, True, go)

    def @@ll_club_transfer(self, «token, club, athlete»):
        def go(me):
            c = self._club(club)
            self._athlete(athlete)
            if not self._role(c.id, athlete):
                raise NotFound("not a member")
            if c.owner != me:
                raise Denied("not the owner")
            if athlete == me:
                raise Conflict("already the owner")
            self._members[(c.id, me)].role = "admin"
            self._members[(c.id, athlete)].role = "owner"
            c.owner = athlete
        return self._call(token, True, go)

    # Comments.

    def @@ll_comment_post(self, «token, kind, target, text»):
        def go(me):
            _kind(kind)
            _text(text)
            owner = self._target(kind, target)
            if kind == "club":
                if not self._role(target, me):
                    raise Denied("not a member")
            else:
                self._see(me, owner)
            fault = self._fault("post")
            if fault in ("retryable", "failed"):
                raise Retryable("try again")
            cid = self._new_id()
            self._comments[cid] = _Row(id=cid, author=me, kind=kind, target=target, day=self._today, text=text)
            if fault == "lost":
                raise Retryable("try again")
            return cid
        return self._call(token, True, go)

    def @@ll_comment_get(self, «token, comment»):
        def go(me):
            c = self._get(self._comments, comment, "comment")
            owner = self._target(c.kind, c.target)
            if owner:
                self._see(me, owner)
            return self._comment_view(c)
        return self._call(token, True, go)

    def @@ll_comment_edit(self, «token, comment, text»):
        def go(me):
            _text(text)
            c = self._get(self._comments, comment, "comment")
            self._own(me, c.author)
            c.text = text
        return self._call(token, True, go)

    def @@ll_comment_delete(self, «token, comment»):
        def go(me):
            c = self._get(self._comments, comment, "comment")
            owner = self._target(c.kind, c.target)
            if c.kind == "club":
                allowed = self._role(c.target, me) in ("owner", "admin")
            else:
                allowed = owner == me
            if c.author != me and not allowed:
                raise Denied("not allowed")
            del self._comments[c.id]
        return self._call(token, True, go)

    def @@ll_comments_list(self, «token, kind, target, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            _kind(kind)
            owner = self._target(kind, target)
            if owner:
                self._see(me, owner)
            rows = sorted((c for c in self._comments.values() if c.kind == kind and c.target == target),
                          key=lambda c: c.id)
            return _slice([self._comment_view(c) for c in rows], off, limit)
        return self._call(token, True, go)

    def @@ll_comments_by(self, «token, athlete, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            self._athlete(athlete)
            rows = []
            for c in sorted(self._comments.values(), key=lambda c: c.id):
                owner = self._target(c.kind, c.target)
                if c.author == athlete and (not owner or self._can_see(me, owner)):
                    rows.append(self._comment_view(c))
            return _slice(rows, off, limit)
        return self._call(token, True, go)

    def @@ll_comments_count(self, «token, kind, target»):
        def go(me):
            _kind(kind)
            owner = self._target(kind, target)
            if owner:
                self._see(me, owner)
            return sum(1 for c in self._comments.values() if c.kind == kind and c.target == target)
        return self._call(token, True, go)

    # Follows.

    def @@ll_follow(self, «token, athlete»):
        def go(me):
            self._athlete(athlete)
            if athlete == me or (me, athlete) in self._follows:
                raise Conflict("cannot follow")
            self._follows.add((me, athlete))
        return self._call(token, True, go)

    def @@ll_unfollow(self, «token, athlete»):
        def go(me):
            self._athlete(athlete)
            if (me, athlete) not in self._follows:
                raise NotFound("not following")
            self._follows.discard((me, athlete))
        return self._call(token, True, go)

    def @@ll_followers(self, «token, athlete, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            self._athlete(athlete)
            return _slice(sorted(a for a, b in self._follows if b == athlete), off, limit)
        return self._call(token, True, go)

    def @@ll_following(self, «token, athlete, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            self._athlete(athlete)
            return _slice(sorted(b for a, b in self._follows if a == athlete), off, limit)
        return self._call(token, True, go)

    def @@ll_follows(self, «token, follower, followee»):
        def go(me):
            self._athlete(follower)
            self._athlete(followee)
            return (follower, followee) in self._follows
        return self._call(token, True, go)

    # Uploads.

    def _upload(self, me, upload):
        u = self._get(self._uploads, upload, "upload")
        self._own(me, u.athlete)
        return u

    def @@ll_upload_begin(self, «token, day, title, key»):
        def go(me):
            _day(day)
            _word(title)
            if key != "":
                _word(key)
                taken = any(w.athlete == me and w.key == key for w in self._workouts.values()) or any(
                    u.athlete == me and u.key == key and u.state != "committed" for u in self._uploads.values())
                if taken:
                    raise Conflict(f"key {key} in use")
            fault = self._fault("begin")
            if fault in ("retryable", "failed"):
                raise Retryable("try again")
            uid = self._new_id()
            self._uploads[uid] = _Row(id=uid, athlete=me, day=day, title=title, key=key, state="open", workout=0,
                                      lines=[])
            if fault == "lost":
                raise Retryable("try again")
            return uid
        return self._call(token, True, go)

    def @@ll_upload_add(self, «token, upload, exercise, grams, reps»):
        def go(me):
            _load(grams, reps)
            u = self._get(self._uploads, upload, "upload")
            self._get(self._exercises, exercise, "exercise")
            self._own(me, u.athlete)
            if u.state != "open":
                raise Conflict(f"upload is {u.state}")
            if len(u.lines) >= _SETS_MAX:
                raise Conflict("upload is full")
            fault = self._fault("add")
            if fault == "retryable":
                raise Retryable("try again")
            if fault == "failed":
                u.state = "failed"
                raise Failed("upload damaged")
            u.lines.append((exercise, grams, reps))
            if fault == "lost":
                raise Retryable("try again")
            return len(u.lines)
        return self._call(token, True, go)

    def @@ll_upload_commit(self, «token, upload»):
        def go(me):
            u = self._upload(me, upload)
            if u.state != "open":
                raise Conflict(f"upload is {u.state}")
            if not u.lines:
                raise Conflict("upload is empty")
            fault = self._fault("commit")
            if fault == "retryable":
                raise Retryable("try again")
            if fault == "failed":
                u.state = "failed"
                raise Failed("upload damaged")
            w = self._make_workout(me, u.day, u.title, u.key)
            for e, g, r in u.lines:
                self._add_set(w, e, g, r)
            u.state, u.workout, u.lines = "committed", w.id, []
            if fault == "lost":
                raise Retryable("try again")
            return w.id
        return self._call(token, True, go)

    def @@ll_upload_abort(self, «token, upload»):
        def go(me):
            u = self._upload(me, upload)
            if u.state == "committed":
                raise Conflict("upload is committed")
            del self._uploads[u.id]
        return self._call(token, True, go)

    def @@ll_upload_get(self, «token, upload»):
        return self._call(token, True, lambda me: self._upload_view(self._upload(me, upload)))

    def @@ll_uploads_list(self, «token, cursor, limit»):
        def go(me):
            off = _cursor(cursor, limit)
            rows = sorted((u for u in self._uploads.values() if u.athlete == me), key=lambda u: u.id)
            return _slice([self._upload_view(u) for u in rows], off, limit)
        return self._call(token, True, go)


def connect():
    """Load the store. Not counted as a call."""
    if "_ORACLE_FIXTURE" in globals():
        return Client(globals()["_ORACLE_FIXTURE"], None)
    try:
        with open(_FIXTURE) as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    return Client(text, _STATE)
