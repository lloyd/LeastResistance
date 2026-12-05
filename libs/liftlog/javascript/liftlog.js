"use strict";
// liftlog: a workout-logging site. See liftlog.md.
const fs = require("fs");

const FIXTURE = "liftlog_fixture.txt";
const STATE = "liftlog_state.txt";
const SLUG = /^[a-z0-9_]{1,24}$/;
const WORD = /^[A-Za-z0-9_.:-]{1,32}$/;
const CURSOR = /^c[1-9][0-9]{0,8}$/;
const TEXT = /^[ -~]{1,140}$/;
const MAX_DAY = 100000;
const MAX_GRAMS = 1000000;
const MAX_REPS = 1000;
const MAX_WAIT = 10000;
const PAGE_MAX = 50;
const BATCH_MAX = 50;
const SET_BATCH_MAX = 20;
const SETS_MAX = 50;
const TAGS_MAX = 8;
const KINDS = ["workout", "record", "club"];

class LibError extends Error {
  constructor(code, message) {
    super(message);
    this.code = code;
    this.name = this.constructor.name;
  }
}
class Invalid extends LibError { constructor(m) { super("invalid", m); } }
class NotFound extends LibError { constructor(m) { super("not_found", m); } }
class Conflict extends LibError { constructor(m) { super("conflict", m); } }
class Denied extends LibError { constructor(m) { super("denied", m); } }
class Unauthorized extends LibError { constructor(m) { super("unauthorized", m); } }
class Expired extends LibError { constructor(m) { super("expired", m); } }
class RateLimited extends LibError { constructor(m) { super("rate_limited", m); } }
class Retryable extends LibError { constructor(m) { super("retryable", m); } }
class Failed extends LibError { constructor(m) { super("failed", m); } }

const isInt = (v) => Number.isSafeInteger(v);
const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
const byId = (a, b) => a.id - b.id;
const pairCmp = (a, b) => a[0] - b[0] || cmp(a[1], b[1]);

function slug(s) {
  if (typeof s !== "string" || !SLUG.test(s)) throw new Invalid(`bad name ${s}`);
}
function word(s) {
  if (typeof s !== "string" || !WORD.test(s)) throw new Invalid(`bad word ${s}`);
}
function checkText(s) {
  if (typeof s !== "string" || !TEXT.test(s) || s[0] === " " || s[s.length - 1] === " ") throw new Invalid("bad text");
}
function range(v, lo, hi, what) {
  if (!isInt(v) || v < lo || v > hi) throw new Invalid(`bad ${what} ${v}`);
}
const day = (d) => range(d, 0, MAX_DAY, "day");
function load(grams, reps) {
  range(grams, 0, MAX_GRAMS, "grams");
  range(reps, 1, MAX_REPS, "reps");
}
function kindOf(kind) {
  if (!KINDS.includes(kind)) throw new Invalid(`bad kind ${kind}`);
}
// The offset a cursor stands for, after checking it and the page size.
function cursorOffset(cursor, limit) {
  range(limit, 1, PAGE_MAX, "limit");
  if (cursor === "") return 0;
  if (typeof cursor !== "string" || !CURSOR.test(cursor)) throw new Invalid(`bad cursor ${cursor}`);
  return Number(cursor.slice(1));
}
function slice(items, off, limit) {
  const end = off + limit;
  return [items.slice(off, end), end < items.length ? `c${end}` : ""];
}
function idList(ids, cap) {
  if (!Array.isArray(ids) || ids.length < 1 || ids.length > cap || !ids.every(isInt)) throw new Invalid("bad id list");
  return [...new Set(ids)].sort((a, b) => a - b);
}

function parse(textIn) {
  const db = {
    athletes: new Map(), exercises: new Map(), workouts: new Map(), sets: new Map(), records: new Map(),
    clubs: new Map(), comments: new Map(), uploads: new Map(), tags: [], members: [], invites: [], follows: [],
    today: 0, limit: null, ttl: 0, faults: new Map(), ids: 0,
  };
  for (const line of textIn.split("\n")) {
    const f = line.split(" ");
    const op = f[0];
    const n = f.slice(1).map((x) => (/^-?[0-9]+$/.test(x) ? Number(x) : 0));
    if (op === "athlete" && f.length >= 6) {
      db.athletes.set(n[0], { id: n[0], handle: f[2], password: f[3], name: f[4], hidden: n[4] !== 0 });
    } else if (op === "exercise" && f.length >= 4) {
      db.exercises.set(n[0], { id: n[0], name: f[2], group: f[3] });
    } else if (op === "workout" && f.length >= 6) {
      db.workouts.set(n[0], { id: n[0], athlete: n[1], day: n[2], title: f[4], key: f[5] === "-" ? "" : f[5] });
    } else if (op === "set" && f.length >= 6) {
      db.sets.set(n[0], { id: n[0], workout: n[1], exercise: n[2], grams: n[3], reps: n[4] });
    } else if (op === "tag" && f.length >= 3) {
      if (!db.tags.some((t) => t[0] === n[0] && t[1] === f[2])) db.tags.push([n[0], f[2]]);
    } else if (op === "record" && f.length >= 8) {
      db.records.set(n[0], { id: n[0], athlete: n[1], exercise: n[2], grams: n[3], reps: n[4], day: n[5], workout: n[6] });
    } else if (op === "club" && f.length >= 5) {
      db.clubs.set(n[0], { id: n[0], name: f[2], owner: n[2], open: n[3] !== 0 });
    } else if (op === "member" && f.length >= 5) {
      db.members = db.members.filter((m) => !(m.club === n[0] && m.athlete === n[1]));
      db.members.push({ club: n[0], athlete: n[1], role: f[3], since: n[3] });
    } else if (op === "invite" && f.length >= 3) {
      if (!db.invites.some((p) => p[0] === n[0] && p[1] === n[1])) db.invites.push([n[0], n[1]]);
    } else if (op === "follow" && f.length >= 3) {
      if (!db.follows.some((p) => p[0] === n[0] && p[1] === n[1])) db.follows.push([n[0], n[1]]);
    } else if (op === "comment" && f.length >= 7) {
      db.comments.set(n[0], { id: n[0], author: n[1], kind: f[3], target: n[3], day: n[4], text: f.slice(6).join(" ") });
    } else if (op === "upload" && f.length >= 8) {
      db.uploads.set(n[0], {
        id: n[0], athlete: n[1], day: n[2], title: f[4], key: f[5] === "-" ? "" : f[5], state: f[6], workout: n[6], lines: [],
      });
    } else if (op === "line" && f.length >= 5 && db.uploads.has(n[0])) {
      db.uploads.get(n[0]).lines.push([n[1], n[2], n[3]]);
    } else if (op === "today" && f.length >= 2) {
      db.today = n[0];
    } else if (op === "limit" && f.length >= 3 && n[0] > 0 && n[1] > 0) {
      db.limit = [n[0], n[1]];
    } else if (op === "ttl" && f.length >= 2) {
      db.ttl = n[0];
    } else if (op === "fault" && f.length >= 4) {
      db.faults.set(`${f[1]} ${n[1]}`, f[3]);
    } else if (op === "ids" && f.length >= 2) {
      db.ids = n[0];
    }
  }
  return db;
}

class Client {
  constructor(textIn, save) {
    const db = parse(textIn);
    Object.assign(this, {
      _athletes: db.athletes, _exercises: db.exercises, _workouts: db.workouts, _sets: db.sets, _records: db.records,
      _clubs: db.clubs, _comments: db.comments, _uploads: db.uploads, _tags: db.tags, _members: db.members,
      _invites: db.invites, _follows: db.follows, _today: db.today, _limit: db.limit, _ttl: db.ttl, _faults: db.faults,
    });
    let top = 0;
    for (const table of [db.athletes, db.exercises, db.workouts, db.sets, db.records, db.clubs, db.comments, db.uploads]) {
      for (const id of table.keys()) top = Math.max(top, id);
    }
    this._nextId = Math.max(db.ids, top + 1);
    this._sessions = new Map();
    this._logins = 0;
    this._clock = 0;
    this._window = -1;
    this._used = 0;
    this._tally = new Map();
    this._save = save;
    this._calls = 0;
  }

  _dump() {
    const out = [];
    const rows = (m) => [...m.values()].sort(byId);
    for (const a of rows(this._athletes)) out.push(`athlete ${a.id} ${a.handle} ${a.password} ${a.name} ${a.hidden ? 1 : 0}`);
    for (const e of rows(this._exercises)) out.push(`exercise ${e.id} ${e.name} ${e.group}`);
    for (const w of rows(this._workouts)) out.push(`workout ${w.id} ${w.athlete} ${w.day} ${w.title} ${w.key || "-"}`);
    for (const s of rows(this._sets)) out.push(`set ${s.id} ${s.workout} ${s.exercise} ${s.grams} ${s.reps}`);
    for (const [w, t] of [...this._tags].sort(pairCmp)) out.push(`tag ${w} ${t}`);
    for (const r of rows(this._records)) {
      out.push(`record ${r.id} ${r.athlete} ${r.exercise} ${r.grams} ${r.reps} ${r.day} ${r.workout}`);
    }
    for (const c of rows(this._clubs)) out.push(`club ${c.id} ${c.name} ${c.owner} ${c.open ? 1 : 0}`);
    const members = [...this._members].sort((a, b) => a.club - b.club || a.athlete - b.athlete);
    for (const m of members) out.push(`member ${m.club} ${m.athlete} ${m.role} ${m.since}`);
    for (const [c, a] of [...this._invites].sort(pairCmp)) out.push(`invite ${c} ${a}`);
    for (const [a, b] of [...this._follows].sort(pairCmp)) out.push(`follow ${a} ${b}`);
    for (const c of rows(this._comments)) out.push(`comment ${c.id} ${c.author} ${c.kind} ${c.target} ${c.day} ${c.text}`);
    for (const u of rows(this._uploads)) {
      out.push(`upload ${u.id} ${u.athlete} ${u.day} ${u.title} ${u.key || "-"} ${u.state} ${u.workout}`);
      for (const [e, g, r] of u.lines) out.push(`line ${u.id} ${e} ${g} ${r}`);
    }
    return out.map((l) => l + "\n").join("");
  }

  _done() {
    if (this._save) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
  }

  _openCall(fn) {
    this._calls++;
    this._clock++;
    try {
      return fn();
    } finally {
      this._done();
    }
  }

  // Counts the call, ticks the clock, checks the session and, for a metered
  // function, the rate limit, then runs fn with the athlete id.
  _call(token, metered, fn) {
    this._calls++;
    this._clock++;
    try {
      const me = this._session(token);
      if (metered) this._meter();
      return fn(me);
    } finally {
      this._done();
    }
  }

  _session(token) {
    const s = typeof token === "string" ? this._sessions.get(token) : undefined;
    if (s === undefined) throw new Unauthorized("no such session");
    if (this._ttl && s.uses >= this._ttl) {
      this._sessions.delete(token);
      throw new Expired("session expired");
    }
    s.uses++;
    return s.athlete;
  }

  _meter() {
    if (this._limit === null) return;
    const [most, per] = this._limit;
    const w = Math.floor((this._clock - 1) / per);
    if (w !== this._window) {
      this._window = w;
      this._used = 0;
    }
    if (this._used >= most) throw new RateLimited("rate limited");
    this._used++;
  }

  _fault(op) {
    const n = (this._tally.get(op) || 0) + 1;
    this._tally.set(op, n);
    return this._faults.get(`${op} ${n}`) || "";
  }

  _newId() {
    return this._nextId++;
  }

  static _get(table, key, what) {
    const row = isInt(key) ? table.get(key) : undefined;
    if (row === undefined) throw new NotFound(`no ${what} ${key}`);
    return row;
  }

  _athlete(a) {
    return Client._get(this._athletes, a, "athlete");
  }

  _workout(w) {
    return Client._get(this._workouts, w, "workout");
  }

  _club(c) {
    return Client._get(this._clubs, c, "club");
  }

  _exercise(e) {
    return Client._get(this._exercises, e, "exercise");
  }

  _isFollowing(a, b) {
    return this._follows.some((p) => p[0] === a && p[1] === b);
  }

  _canSee(me, athlete) {
    return athlete === me || !this._athletes.get(athlete).hidden || this._isFollowing(athlete, me);
  }

  _see(me, athlete) {
    if (!this._canSee(me, athlete)) throw new Denied("hidden athlete");
  }

  static _own(me, athlete) {
    if (athlete !== me) throw new Denied("not yours");
  }

  _member(club, athlete) {
    return this._members.find((m) => m.club === club && m.athlete === athlete);
  }

  _role(club, athlete) {
    const m = this._member(club, athlete);
    return m ? m.role : "";
  }

  _hasTag(w, tag) {
    return this._tags.some((t) => t[0] === w && t[1] === tag);
  }

  // The athlete whose visibility guards a comment target, or 0 for a club.
  _target(kind, target) {
    if (kind === "workout") return this._workout(target).athlete;
    if (kind === "record") return Client._get(this._records, target, "record").athlete;
    this._club(target);
    return 0;
  }

  _setsOf(w) {
    return [...this._sets.values()].filter((s) => s.workout === w).sort(byId);
  }

  static _athleteView(a) {
    return { id: a.id, handle: a.handle, name: a.name, hidden: a.hidden };
  }

  static _exerciseView(e) {
    return { id: e.id, name: e.name, group: e.group };
  }

  _workoutViews(rows) {
    const counts = new Map();
    for (const s of this._sets.values()) counts.set(s.workout, (counts.get(s.workout) || 0) + 1);
    return rows.map((w) => ({ id: w.id, athlete: w.athlete, day: w.day, title: w.title, key: w.key, sets: counts.get(w.id) || 0 }));
  }

  _workoutView(w) {
    return this._workoutViews([w])[0];
  }

  static _setView(s) {
    return { id: s.id, workout: s.workout, exercise: s.exercise, grams: s.grams, reps: s.reps };
  }

  static _recordView(r) {
    return { id: r.id, athlete: r.athlete, exercise: r.exercise, grams: r.grams, reps: r.reps, day: r.day, workout: r.workout };
  }

  _clubView(c) {
    const members = this._members.filter((m) => m.club === c.id).length;
    return { id: c.id, name: c.name, owner: c.owner, open: c.open, members };
  }

  static _commentView(c) {
    return { id: c.id, author: c.author, kind: c.kind, target: c.target, day: c.day, text: c.text };
  }

  static _uploadView(u) {
    return { id: u.id, day: u.day, title: u.title, key: u.key, state: u.state, workout: u.workout, lines: u.lines.length };
  }

  // Raises the athlete's record for the exercise if the set beats it.
  _bump(athlete, exercise, grams, reps, d, workout) {
    for (const r of this._records.values()) {
      if (r.athlete === athlete && r.exercise === exercise) {
        if (grams > r.grams || (grams === r.grams && reps > r.reps)) Object.assign(r, { grams, reps, day: d, workout });
        return;
      }
    }
    const id = this._newId();
    this._records.set(id, { id, athlete, exercise, grams, reps, day: d, workout });
  }

  _addSet(w, exercise, grams, reps) {
    const id = this._newId();
    this._sets.set(id, { id, workout: w.id, exercise, grams, reps });
    this._bump(w.athlete, exercise, grams, reps, w.day, w.id);
    return id;
  }

  _newWorkout(athlete, d, title, key) {
    const w = { id: this._newId(), athlete, day: d, title, key };
    this._workouts.set(w.id, w);
    return w;
  }

  _findAthlete(handle) {
    return [...this._athletes.values()].find((a) => a.handle === handle);
  }

  _upload(me, upload) {
    const u = Client._get(this._uploads, upload, "upload");
    Client._own(me, u.athlete);
    return u;
  }

  // Sessions and the site.

  @@ll_register(«handle, password, name») {
    return this._openCall(() => {
      slug(handle);
      word(password);
      word(name);
      if (this._findAthlete(handle)) throw new Conflict(`handle ${handle} taken`);
      const id = this._newId();
      this._athletes.set(id, { id, handle, password, name, hidden: false });
      return id;
    });
  }

  @@ll_login(«handle, password») {
    return this._openCall(() => {
      slug(handle);
      word(password);
      const a = this._findAthlete(handle);
      if (!a || a.password !== password) throw new Denied("bad credentials");
      this._logins++;
      const token = `tok${this._logins}`;
      this._sessions.set(token, { athlete: a.id, uses: 0 });
      return token;
    });
  }

  @@ll_logout(«token») {
    return this._call(token, false, () => {
      this._sessions.delete(token);
    });
  }

  @@ll_whoami(«token») {
    return this._call(token, true, (me) => me);
  }

  @@ll_today(«token») {
    return this._call(token, true, () => this._today);
  }

  @@ll_quota(«token») {
    return this._call(token, false, () => {
      if (this._limit === null) return -1;
      const [most, per] = this._limit;
      if (Math.floor((this._clock - 1) / per) !== this._window) return most;
      return most - this._used;
    });
  }

  @@ll_retry_after(«token») {
    return this._call(token, false, () => {
      if (this._limit === null) return 0;
      const [most, per] = this._limit;
      const w = Math.floor((this._clock - 1) / per);
      if (w !== this._window || this._used < most) return 0;
      return (w + 1) * per - this._clock;
    });
  }

  @@ll_wait(«token, ticks») {
    return this._call(token, false, () => {
      range(ticks, 1, MAX_WAIT, "ticks");
      this._clock += ticks - 1;
    });
  }

  // Athletes.

  @@ll_athlete_get(«token, athlete») {
    return this._call(token, true, () => Client._athleteView(this._athlete(athlete)));
  }

  @@ll_athlete_find(«token, handle») {
    return this._call(token, true, () => {
      slug(handle);
      const a = this._findAthlete(handle);
      if (!a) throw new NotFound(`no athlete ${handle}`);
      return Client._athleteView(a);
    });
  }

  @@ll_athletes_get_many(«token, ids») {
    return this._call(token, true, () => idList(ids, BATCH_MAX).map((a) => Client._athleteView(this._athlete(a))));
  }

  @@ll_athletes_list(«token, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      return slice([...this._athletes.values()].sort(byId).map(Client._athleteView), off, limit);
    });
  }

  @@ll_athletes_search(«token, prefix, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      if (prefix !== "") slug(prefix);
      const rows = [...this._athletes.values()].filter((a) => a.handle.startsWith(prefix)).sort((a, b) => cmp(a.handle, b.handle));
      return slice(rows.map(Client._athleteView), off, limit);
    });
  }

  @@ll_athlete_rename(«token, name») {
    return this._call(token, true, (me) => {
      word(name);
      this._athletes.get(me).name = name;
    });
  }

  @@ll_athlete_set_hidden(«token, hidden») {
    return this._call(token, true, (me) => {
      if (typeof hidden !== "boolean") throw new Invalid("bad flag");
      this._athletes.get(me).hidden = hidden;
    });
  }

  @@ll_athlete_stats(«token, athlete») {
    return this._call(token, true, (me) => {
      this._athlete(athlete);
      this._see(me, athlete);
      const ws = new Set([...this._workouts.values()].filter((w) => w.athlete === athlete).map((w) => w.id));
      const sets = [...this._sets.values()].filter((s) => ws.has(s.workout));
      const records = [...this._records.values()].filter((r) => r.athlete === athlete).length;
      const volume = sets.reduce((t, s) => t + s.grams * s.reps, 0);
      return { workouts: ws.size, sets: sets.length, volume, records };
    });
  }

  // Exercises.

  @@ll_exercise_get(«token, exercise») {
    return this._call(token, true, () => Client._exerciseView(this._exercise(exercise)));
  }

  @@ll_exercise_find(«token, name») {
    return this._call(token, true, () => {
      slug(name);
      const e = [...this._exercises.values()].find((x) => x.name === name);
      if (!e) throw new NotFound(`no exercise ${name}`);
      return Client._exerciseView(e);
    });
  }

  @@ll_exercises_get_many(«token, ids») {
    return this._call(token, true, () => idList(ids, BATCH_MAX).map((e) => this._exercise(e)).map(Client._exerciseView));
  }

  @@ll_exercises_list(«token, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      return slice([...this._exercises.values()].sort(byId).map(Client._exerciseView), off, limit);
    });
  }

  @@ll_exercises_in_group(«token, group, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      slug(group);
      const rows = [...this._exercises.values()].filter((e) => e.group === group).sort((a, b) => cmp(a.name, b.name));
      return slice(rows.map(Client._exerciseView), off, limit);
    });
  }

  @@ll_exercise_create(«token, name, group») {
    return this._call(token, true, () => {
      slug(name);
      slug(group);
      if ([...this._exercises.values()].some((e) => e.name === name)) throw new Conflict(`exercise ${name} exists`);
      const id = this._newId();
      this._exercises.set(id, { id, name, group });
      return id;
    });
  }

  // Workouts.

  @@ll_workout_create(«token, day, title») {
    return this._call(token, true, (me) => {
      range(day, 0, MAX_DAY, "day");
      word(title);
      return this._newWorkout(me, day, title, "").id;
    });
  }

  @@ll_workout_get(«token, workout») {
    return this._call(token, true, (me) => {
      const w = this._workout(workout);
      this._see(me, w.athlete);
      return this._workoutView(w);
    });
  }

  @@ll_workout_find(«token, athlete, key») {
    return this._call(token, true, (me) => {
      word(key);
      this._athlete(athlete);
      this._see(me, athlete);
      const w = [...this._workouts.values()].find((x) => x.athlete === athlete && x.key === key);
      if (!w) throw new NotFound(`no workout with key ${key}`);
      return this._workoutView(w);
    });
  }

  @@ll_workouts_get_many(«token, ids») {
    return this._call(token, true, (me) => {
      const rows = idList(ids, BATCH_MAX).map((w) => this._workout(w));
      for (const w of rows) this._see(me, w.athlete);
      return this._workoutViews(rows);
    });
  }

  @@ll_workouts_list(«token, athlete, first, last, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      day(first);
      day(last);
      if (first > last) throw new Invalid("first day after last");
      this._athlete(athlete);
      this._see(me, athlete);
      const rows = [...this._workouts.values()]
        .filter((w) => w.athlete === athlete && w.day >= first && w.day <= last)
        .sort((a, b) => a.day - b.day || a.id - b.id);
      return slice(this._workoutViews(rows), off, limit);
    });
  }

  @@ll_feed(«token, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      const rows = [...this._workouts.values()]
        .filter((w) => this._isFollowing(me, w.athlete) && this._canSee(me, w.athlete))
        .sort((a, b) => b.day - a.day || b.id - a.id);
      return slice(this._workoutViews(rows), off, limit);
    });
  }

  @@ll_workout_rename(«token, workout, title») {
    return this._call(token, true, (me) => {
      word(title);
      const w = this._workout(workout);
      Client._own(me, w.athlete);
      w.title = title;
    });
  }

  @@ll_workout_move(«token, workout, day») {
    return this._call(token, true, (me) => {
      range(day, 0, MAX_DAY, "day");
      const w = this._workout(workout);
      Client._own(me, w.athlete);
      w.day = day;
    });
  }

  @@ll_workout_delete(«token, workout») {
    return this._call(token, true, (me) => {
      const w = this._workout(workout);
      Client._own(me, w.athlete);
      this._workouts.delete(w.id);
      for (const s of this._setsOf(w.id)) this._sets.delete(s.id);
      this._tags = this._tags.filter((t) => t[0] !== w.id);
      for (const c of [...this._comments.values()]) {
        if (c.kind === "workout" && c.target === w.id) this._comments.delete(c.id);
      }
    });
  }

  @@ll_workout_copy(«token, workout, day») {
    return this._call(token, true, (me) => {
      range(day, 0, MAX_DAY, "day");
      const src = this._workout(workout);
      this._see(me, src.athlete);
      const w = this._newWorkout(me, day, src.title, "");
      for (const s of this._setsOf(src.id)) this._addSet(w, s.exercise, s.grams, s.reps);
      return w.id;
    });
  }

  @@ll_workout_tag(«token, workout, tag») {
    return this._call(token, true, (me) => {
      slug(tag);
      const w = this._workout(workout);
      Client._own(me, w.athlete);
      if (this._hasTag(w.id, tag)) throw new Conflict(`already tagged ${tag}`);
      if (this._tags.filter((t) => t[0] === w.id).length >= TAGS_MAX) throw new Conflict("too many tags");
      this._tags.push([w.id, tag]);
    });
  }

  @@ll_workout_untag(«token, workout, tag») {
    return this._call(token, true, (me) => {
      slug(tag);
      const w = this._workout(workout);
      Client._own(me, w.athlete);
      if (!this._hasTag(w.id, tag)) throw new NotFound(`not tagged ${tag}`);
      this._tags = this._tags.filter((t) => !(t[0] === w.id && t[1] === tag));
    });
  }

  @@ll_workout_tags(«token, workout») {
    return this._call(token, true, (me) => {
      const w = this._workout(workout);
      this._see(me, w.athlete);
      return this._tags.filter((t) => t[0] === w.id).map((t) => t[1]).sort(cmp);
    });
  }

  @@ll_workouts_tagged(«token, athlete, tag, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      slug(tag);
      this._athlete(athlete);
      this._see(me, athlete);
      const rows = [...this._workouts.values()].filter((w) => w.athlete === athlete && this._hasTag(w.id, tag)).sort(byId);
      return slice(this._workoutViews(rows), off, limit);
    });
  }

  // Sets.

  @@ll_set_add(«token, workout, exercise, grams, reps») {
    return this._call(token, true, (me) => {
      load(grams, reps);
      const w = this._workout(workout);
      this._exercise(exercise);
      Client._own(me, w.athlete);
      if (this._setsOf(w.id).length >= SETS_MAX) throw new Conflict("workout is full");
      return this._addSet(w, exercise, grams, reps);
    });
  }

  @@ll_set_get(«token, set») {
    return this._call(token, true, (me) => {
      const s = Client._get(this._sets, set, "set");
      this._see(me, this._workouts.get(s.workout).athlete);
      return Client._setView(s);
    });
  }

  @@ll_set_update(«token, set, grams, reps») {
    return this._call(token, true, (me) => {
      load(grams, reps);
      const s = Client._get(this._sets, set, "set");
      const w = this._workouts.get(s.workout);
      Client._own(me, w.athlete);
      s.grams = grams;
      s.reps = reps;
      this._bump(w.athlete, s.exercise, grams, reps, w.day, w.id);
    });
  }

  @@ll_set_delete(«token, set») {
    return this._call(token, true, (me) => {
      const s = Client._get(this._sets, set, "set");
      Client._own(me, this._workouts.get(s.workout).athlete);
      this._sets.delete(s.id);
    });
  }

  @@ll_sets_list(«token, workout, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      const w = this._workout(workout);
      this._see(me, w.athlete);
      return slice(this._setsOf(w.id).map(Client._setView), off, limit);
    });
  }

  @@ll_sets_for_workouts(«token, ids») {
    return this._call(token, true, (me) => {
      const rows = idList(ids, SET_BATCH_MAX).map((w) => this._workout(w));
      for (const w of rows) this._see(me, w.athlete);
      return rows.flatMap((w) => this._setsOf(w.id).map(Client._setView));
    });
  }

  @@ll_sets_by_exercise(«token, athlete, exercise, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      this._athlete(athlete);
      this._exercise(exercise);
      this._see(me, athlete);
      const rows = [...this._sets.values()]
        .filter((s) => s.exercise === exercise && this._workouts.get(s.workout).athlete === athlete)
        .sort(byId);
      return slice(rows.map(Client._setView), off, limit);
    });
  }

  // Personal records.

  @@ll_record_get(«token, record») {
    return this._call(token, true, (me) => {
      const r = Client._get(this._records, record, "record");
      this._see(me, r.athlete);
      return Client._recordView(r);
    });
  }

  @@ll_record_find(«token, athlete, exercise») {
    return this._call(token, true, (me) => {
      this._athlete(athlete);
      this._exercise(exercise);
      this._see(me, athlete);
      const r = [...this._records.values()].find((x) => x.athlete === athlete && x.exercise === exercise);
      if (!r) throw new NotFound("no record");
      return Client._recordView(r);
    });
  }

  @@ll_records_get_many(«token, ids») {
    return this._call(token, true, (me) => {
      const rows = idList(ids, BATCH_MAX).map((r) => Client._get(this._records, r, "record"));
      for (const r of rows) this._see(me, r.athlete);
      return rows.map(Client._recordView);
    });
  }

  @@ll_records_list(«token, athlete, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      this._athlete(athlete);
      this._see(me, athlete);
      const rows = [...this._records.values()].filter((r) => r.athlete === athlete).sort((a, b) => a.exercise - b.exercise);
      return slice(rows.map(Client._recordView), off, limit);
    });
  }

  @@ll_records_since(«token, athlete, day, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      range(day, 0, MAX_DAY, "day");
      this._athlete(athlete);
      this._see(me, athlete);
      const rows = [...this._records.values()]
        .filter((r) => r.athlete === athlete && r.day >= day)
        .sort((a, b) => a.exercise - b.exercise);
      return slice(rows.map(Client._recordView), off, limit);
    });
  }

  // Clubs.

  @@ll_club_create(«token, name, open») {
    return this._call(token, true, (me) => {
      slug(name);
      if (typeof open !== "boolean") throw new Invalid("bad flag");
      if ([...this._clubs.values()].some((c) => c.name === name)) throw new Conflict(`club ${name} exists`);
      const id = this._newId();
      this._clubs.set(id, { id, name, owner: me, open });
      this._members.push({ club: id, athlete: me, role: "owner", since: this._today });
      return id;
    });
  }

  @@ll_club_get(«token, club») {
    return this._call(token, true, () => this._clubView(this._club(club)));
  }

  @@ll_club_find(«token, name») {
    return this._call(token, true, () => {
      slug(name);
      const c = [...this._clubs.values()].find((x) => x.name === name);
      if (!c) throw new NotFound(`no club ${name}`);
      return this._clubView(c);
    });
  }

  @@ll_clubs_list(«token, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      return slice([...this._clubs.values()].sort(byId).map((c) => this._clubView(c)), off, limit);
    });
  }

  @@ll_clubs_of(«token, athlete, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      this._athlete(athlete);
      const rows = this._members.filter((m) => m.athlete === athlete).map((m) => this._clubs.get(m.club)).sort(byId);
      return slice(rows.map((c) => this._clubView(c)), off, limit);
    });
  }

  @@ll_club_join(«token, club») {
    return this._call(token, true, (me) => {
      const c = this._club(club);
      const member = this._member(c.id, me) !== undefined;
      const invited = this._invites.some((p) => p[0] === c.id && p[1] === me);
      if (!(c.open || member || invited)) throw new Denied("club is closed");
      if (member) throw new Conflict("already a member");
      this._invites = this._invites.filter((p) => !(p[0] === c.id && p[1] === me));
      this._members.push({ club: c.id, athlete: me, role: "member", since: this._today });
    });
  }

  @@ll_club_leave(«token, club») {
    return this._call(token, true, (me) => {
      const c = this._club(club);
      const role = this._role(c.id, me);
      if (!role) throw new NotFound("not a member");
      if (role === "owner") throw new Conflict("the owner cannot leave");
      this._members = this._members.filter((m) => !(m.club === c.id && m.athlete === me));
    });
  }

  @@ll_club_members(«token, club, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      const c = this._club(club);
      const rows = this._members.filter((m) => m.club === c.id).sort((a, b) => a.athlete - b.athlete);
      return slice(rows.map((m) => ({ athlete: m.athlete, role: m.role, since: m.since })), off, limit);
    });
  }

  @@ll_club_role(«token, club, athlete») {
    return this._call(token, true, () => {
      const c = this._club(club);
      this._athlete(athlete);
      const role = this._role(c.id, athlete);
      if (!role) throw new NotFound("not a member");
      return role;
    });
  }

  @@ll_club_set_role(«token, club, athlete, role») {
    return this._call(token, true, (me) => {
      if (role !== "admin" && role !== "member") throw new Invalid(`bad role ${role}`);
      const c = this._club(club);
      this._athlete(athlete);
      const m = this._member(c.id, athlete);
      if (!m) throw new NotFound("not a member");
      if (c.owner !== me) throw new Denied("not the owner");
      if (athlete === c.owner) throw new Conflict("the owner keeps its role");
      m.role = role;
    });
  }

  @@ll_club_kick(«token, club, athlete») {
    return this._call(token, true, (me) => {
      const c = this._club(club);
      this._athlete(athlete);
      const target = this._role(c.id, athlete);
      if (!target) throw new NotFound("not a member");
      const mine = this._role(c.id, me);
      if (!(mine === "owner" || (mine === "admin" && target === "member"))) throw new Denied("not allowed");
      if (target === "owner") throw new Conflict("the owner cannot be removed");
      this._members = this._members.filter((m) => !(m.club === c.id && m.athlete === athlete));
    });
  }

  @@ll_club_invite(«token, club, athlete») {
    return this._call(token, true, (me) => {
      const c = this._club(club);
      this._athlete(athlete);
      const mine = this._role(c.id, me);
      if (mine !== "owner" && mine !== "admin") throw new Denied("not an admin");
      if (this._role(c.id, athlete) || this._invites.some((p) => p[0] === c.id && p[1] === athlete)) {
        throw new Conflict("already a member or invited");
      }
      this._invites.push([c.id, athlete]);
    });
  }

  @@ll_club_invites(«token, club, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      const c = this._club(club);
      const mine = this._role(c.id, me);
      if (mine !== "owner" && mine !== "admin") throw new Denied("not an admin");
      const ids = this._invites.filter((p) => p[0] === c.id).map((p) => p[1]).sort((a, b) => a - b);
      return slice(ids, off, limit);
    });
  }

  @@ll_club_rename(«token, club, name») {
    return this._call(token, true, (me) => {
      slug(name);
      const c = this._club(club);
      if (c.owner !== me) throw new Denied("not the owner");
      if ([...this._clubs.values()].some((k) => k.name === name)) throw new Conflict(`club ${name} exists`);
      c.name = name;
    });
  }

  @@ll_club_transfer(«token, club, athlete») {
    return this._call(token, true, (me) => {
      const c = this._club(club);
      this._athlete(athlete);
      const m = this._member(c.id, athlete);
      if (!m) throw new NotFound("not a member");
      if (c.owner !== me) throw new Denied("not the owner");
      if (athlete === me) throw new Conflict("already the owner");
      this._member(c.id, me).role = "admin";
      m.role = "owner";
      c.owner = athlete;
    });
  }

  // Comments.

  @@ll_comment_post(«token, kind, target, text») {
    return this._call(token, true, (me) => {
      kindOf(kind);
      checkText(text);
      const owner = this._target(kind, target);
      if (kind === "club") {
        if (!this._role(target, me)) throw new Denied("not a member");
      } else {
        this._see(me, owner);
      }
      const fault = this._fault("post");
      if (fault === "retryable" || fault === "failed") throw new Retryable("try again");
      const id = this._newId();
      this._comments.set(id, { id, author: me, kind, target, day: this._today, text });
      if (fault === "lost") throw new Retryable("try again");
      return id;
    });
  }

  @@ll_comment_get(«token, comment») {
    return this._call(token, true, (me) => {
      const c = Client._get(this._comments, comment, "comment");
      const owner = this._target(c.kind, c.target);
      if (owner) this._see(me, owner);
      return Client._commentView(c);
    });
  }

  @@ll_comment_edit(«token, comment, text») {
    return this._call(token, true, (me) => {
      checkText(text);
      const c = Client._get(this._comments, comment, "comment");
      Client._own(me, c.author);
      c.text = text;
    });
  }

  @@ll_comment_delete(«token, comment») {
    return this._call(token, true, (me) => {
      const c = Client._get(this._comments, comment, "comment");
      const owner = this._target(c.kind, c.target);
      let allowed;
      if (c.kind === "club") {
        const mine = this._role(c.target, me);
        allowed = mine === "owner" || mine === "admin";
      } else {
        allowed = owner === me;
      }
      if (c.author !== me && !allowed) throw new Denied("not allowed");
      this._comments.delete(c.id);
    });
  }

  @@ll_comments_list(«token, kind, target, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      kindOf(kind);
      const owner = this._target(kind, target);
      if (owner) this._see(me, owner);
      const rows = [...this._comments.values()].filter((c) => c.kind === kind && c.target === target).sort(byId);
      return slice(rows.map(Client._commentView), off, limit);
    });
  }

  @@ll_comments_by(«token, athlete, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      this._athlete(athlete);
      const rows = [];
      for (const c of [...this._comments.values()].sort(byId)) {
        const owner = this._target(c.kind, c.target);
        if (c.author === athlete && (!owner || this._canSee(me, owner))) rows.push(Client._commentView(c));
      }
      return slice(rows, off, limit);
    });
  }

  @@ll_comments_count(«token, kind, target») {
    return this._call(token, true, (me) => {
      kindOf(kind);
      const owner = this._target(kind, target);
      if (owner) this._see(me, owner);
      return [...this._comments.values()].filter((c) => c.kind === kind && c.target === target).length;
    });
  }

  // Follows.

  @@ll_follow(«token, athlete») {
    return this._call(token, true, (me) => {
      this._athlete(athlete);
      if (athlete === me || this._isFollowing(me, athlete)) throw new Conflict("cannot follow");
      this._follows.push([me, athlete]);
    });
  }

  @@ll_unfollow(«token, athlete») {
    return this._call(token, true, (me) => {
      this._athlete(athlete);
      if (!this._isFollowing(me, athlete)) throw new NotFound("not following");
      this._follows = this._follows.filter((p) => !(p[0] === me && p[1] === athlete));
    });
  }

  @@ll_followers(«token, athlete, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      this._athlete(athlete);
      return slice(this._follows.filter((p) => p[1] === athlete).map((p) => p[0]).sort((a, b) => a - b), off, limit);
    });
  }

  @@ll_following(«token, athlete, cursor, limit») {
    return this._call(token, true, () => {
      const off = cursorOffset(cursor, limit);
      this._athlete(athlete);
      return slice(this._follows.filter((p) => p[0] === athlete).map((p) => p[1]).sort((a, b) => a - b), off, limit);
    });
  }

  @@ll_follows(«token, follower, followee») {
    return this._call(token, true, () => {
      this._athlete(follower);
      this._athlete(followee);
      return this._isFollowing(follower, followee);
    });
  }

  // Uploads.

  @@ll_upload_begin(«token, day, title, key») {
    return this._call(token, true, (me) => {
      range(day, 0, MAX_DAY, "day");
      word(title);
      if (key !== "") {
        word(key);
        const taken =
          [...this._workouts.values()].some((w) => w.athlete === me && w.key === key) ||
          [...this._uploads.values()].some((u) => u.athlete === me && u.key === key && u.state !== "committed");
        if (taken) throw new Conflict(`key ${key} in use`);
      }
      const fault = this._fault("begin");
      if (fault === "retryable" || fault === "failed") throw new Retryable("try again");
      const id = this._newId();
      this._uploads.set(id, { id, athlete: me, day, title, key, state: "open", workout: 0, lines: [] });
      if (fault === "lost") throw new Retryable("try again");
      return id;
    });
  }

  @@ll_upload_add(«token, upload, exercise, grams, reps») {
    return this._call(token, true, (me) => {
      load(grams, reps);
      const u = Client._get(this._uploads, upload, "upload");
      this._exercise(exercise);
      Client._own(me, u.athlete);
      if (u.state !== "open") throw new Conflict(`upload is ${u.state}`);
      if (u.lines.length >= SETS_MAX) throw new Conflict("upload is full");
      const fault = this._fault("add");
      if (fault === "retryable") throw new Retryable("try again");
      if (fault === "failed") {
        u.state = "failed";
        throw new Failed("upload damaged");
      }
      u.lines.push([exercise, grams, reps]);
      if (fault === "lost") throw new Retryable("try again");
      return u.lines.length;
    });
  }

  @@ll_upload_commit(«token, upload») {
    return this._call(token, true, (me) => {
      const u = this._upload(me, upload);
      if (u.state !== "open") throw new Conflict(`upload is ${u.state}`);
      if (u.lines.length === 0) throw new Conflict("upload is empty");
      const fault = this._fault("commit");
      if (fault === "retryable") throw new Retryable("try again");
      if (fault === "failed") {
        u.state = "failed";
        throw new Failed("upload damaged");
      }
      const w = this._newWorkout(me, u.day, u.title, u.key);
      for (const [e, g, r] of u.lines) this._addSet(w, e, g, r);
      u.state = "committed";
      u.workout = w.id;
      u.lines = [];
      if (fault === "lost") throw new Retryable("try again");
      return w.id;
    });
  }

  @@ll_upload_abort(«token, upload») {
    return this._call(token, true, (me) => {
      const u = this._upload(me, upload);
      if (u.state === "committed") throw new Conflict("upload is committed");
      this._uploads.delete(u.id);
    });
  }

  @@ll_upload_get(«token, upload») {
    return this._call(token, true, (me) => Client._uploadView(this._upload(me, upload)));
  }

  @@ll_uploads_list(«token, cursor, limit») {
    return this._call(token, true, (me) => {
      const off = cursorOffset(cursor, limit);
      const rows = [...this._uploads.values()].filter((u) => u.athlete === me).sort(byId);
      return slice(rows.map(Client._uploadView), off, limit);
    });
  }
}

// Loads the site. Not counted as a call.
function connect() {
  let content = "";
  try {
    content = fs.readFileSync(FIXTURE, "utf8");
  } catch {
    content = "";
  }
  return new Client(content, STATE);
}

module.exports = {
  connect, LibError, Invalid, NotFound, Conflict, Denied, Unauthorized, Expired, RateLimited, Retryable, Failed,
};
